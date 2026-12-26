#include "../src/cast.h"
#include <cstdio>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using cast::Cast;

static void playsFromTheStart() {
    Cast cast;
    CHECK(!cast.isOn() && !cast.takeStart(1000));
    cast.begin({"channel", "video", "Title", 100}, 1000);
    CHECK(cast.isOn() && cast.isLoading() && !cast.isPaused());
    CHECK(cast.takeStart(1000) == 0.0 && !cast.takeStart(1001));
    cast.show(45);
    CHECK(cast.position() == 1.5 && !cast.isLoading());
}

static void goesOnWhereItWasPaused() {
    Cast cast;
    cast.begin({"channel", "video", "Title", 100}, 1000);
    cast.takeStart(1000);
    cast.show(300);
    cast.pauseOrPlay(2000);
    cast.show(330);  // one that was on its way
    CHECK(cast.isPaused() && cast.position() == 10 && !cast.takeStart(9000));
    cast.pauseOrPlay(9000);
    CHECK(!cast.isPaused() && cast.isLoading() && cast.takeStart(9000) == 10.0);
    cast.show(30);
    CHECK(cast.position() == 11);
}

static void jumps() {
    Cast cast;
    cast.begin({"channel", "video", "Title", 100}, 1000);
    cast.takeStart(1000);
    cast.show(30);
    cast.jump(10, 2000), cast.jump(10, 2100);
    cast.show(60);  // still from before the jump
    CHECK(cast.position() == 21 && !cast.takeStart(2400) && cast.takeStart(2450) == 21.0 && !cast.takeStart(3000));
    cast.jump(-40, 4000);
    CHECK(cast.takeStart(5000) == 0.0);
    cast.jump(500, 6000);
    CHECK(cast.takeStart(7000) == 97.0);
    cast.pauseOrPlay(8000);
    cast.jump(-10, 8000);
    CHECK(cast.position() == 87 && !cast.takeStart(9000));
    cast.pauseOrPlay(9000);
    CHECK(cast.takeStart(9000) == 87.0);
    cast.end();
    CHECK(!cast.isOn());
}

int main() {
    playsFromTheStart();
    goesOnWhereItWasPaused();
    jumps();
}
