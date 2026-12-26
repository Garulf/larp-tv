from larp_tv.schedule import Schedule, by_the_clock
from larp_tv.stream import Item

A, B = Item("a", "A", 100), Item("b", "B", 50)


def test_runs_on_while_nobody_watches():
    schedule = Schedule([A, B], now=1000)
    assert schedule.on_air(1000) == (A, 0)
    assert schedule.on_air(1099) == (A, 99)
    assert schedule.on_air(1120) == (B, 20)
    assert schedule.on_air(1150 + 150 * 3 + 5) == (A, 5)


def test_skip_starts_the_next_one_now():
    schedule = Schedule([A, B], now=0)
    assert schedule.upcoming() == B
    schedule.skip(30)
    assert schedule.on_air(31) == (B, 1)


def test_a_chosen_one_starts_now_and_the_rest_follow():
    schedule = Schedule([A, B], now=0)
    schedule.play(B, 10)
    assert schedule.on_air(11) == (B, 1)
    assert schedule.on_air(61) == (A, 1)


def test_a_chosen_one_that_is_too_new_for_the_schedule():
    schedule, new = Schedule([A, B], now=0), Item("c", "C", 10)
    schedule.play(new, 5)
    assert schedule.on_air(6) == (new, 1)
    assert schedule.on_air(16) == (B, 1)


HOUR = 3600
EPISODES = [Item(str(n), f"Episode {n}", 1200 + n) for n in range(12)]


def test_the_clock_decides_what_is_on():
    """Asked again later, as after a restart, it is as far along as the one that kept running."""
    monday = 1_800_000_000
    for start in range(monday, monday + 30 * HOUR, 5000):
        running = by_the_clock(EPISODES, "x", start)
        item, offset = running.on_air(start + 4 * HOUR)
        again, later = by_the_clock(EPISODES, "x", start + 4 * HOUR).on_air(start + 4 * HOUR)
        assert (again, round(later, 3)) == (item, round(offset, 3))


def test_the_order_is_random_differs_by_channel_and_repeats_nothing_in_a_round():
    now = 1_800_000_000
    one, other = by_the_clock(EPISODES, "x", now), by_the_clock(EPISODES, "y", now)
    assert one.items[:12] != other.items[:12]
    assert one.items[:12] != EPISODES
    assert sorted(i.url for i in one.items[:12]) == sorted(i.url for i in EPISODES)


def test_no_programme_follows_itself():
    for now in range(1_800_000_000, 1_800_000_000 + 60 * HOUR, HOUR):
        items = by_the_clock(EPISODES[:3], "x", now).items
        assert all(a != b for a, b in zip(items, items[1:]))


def test_the_order_of_the_library_does_not_matter():
    now = 1_800_000_000
    assert by_the_clock(EPISODES[::-1], "x", now).items == by_the_clock(EPISODES, "x", now).items
