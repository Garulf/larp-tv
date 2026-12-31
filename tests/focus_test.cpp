#include "../src/focus_controls.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace focus;

static void lookingAtTheGlass() {
    const Vector3 player{0, 0, 1}, eye{0, -2, 1.5f}, forward{0, 1, 0};
    const auto cost = [&](Vector3 at) { return score(player, eye, forward, at, forward, 1.5f); };
    CHECK(cost({0, 3, 1.5f}) >= 0);
    CHECK(cost({0, 3, 1.5f}) < cost({0, 5, 1.5f}));
    CHECK(cost({0, 5, 1.5f}) < cost({0.8f, 3, 1.5f}));
    CHECK(cost({2, 3, 1.5f}) < 0);
    CHECK(cost({0, 3, 4}) < 0);
    CHECK(cost({0, 10.1f, 1.5f}) < 0);
    CHECK(cost({0, -1, 1.5f}) < 0);
    CHECK(score(player, eye, forward, {0, 4, 1}, {0, -1, 0}, 1.5f) < 0);
    CHECK(score(player, eye, {0, -1, 0}, {0, 4, 1}, forward, 1.5f) < 0);
}

static void onePressPerButton() {
    Buttons buttons;
    const auto power = Buttons::bit(Action::Power);
    CHECK(buttons.pressed(1, power) == Action::None);
    CHECK(buttons.pressed(1, 0) == Action::None);
    CHECK(buttons.pressed(1, power) == Action::Power);
    CHECK(buttons.pressed(1, power) == Action::None);
    CHECK(buttons.pressed(2, power) == Action::None);
    for (Action key : {Action::Next, Action::Previous, Action::Louder, Action::Quieter, Action::Watch, Action::Hide}) {
        CHECK(buttons.pressed(2, power | Buttons::bit(key)) == key);
        CHECK(buttons.pressed(2, power | Buttons::bit(key)) == Action::None);
        CHECK(buttons.pressed(2, power) == Action::None);
    }
    buttons = {};
    CHECK(buttons.pressed(2, power) == Action::None);
}

int main() {
    lookingAtTheGlass();
    onePressPerButton();
    std::puts("TV focus passed");
}
