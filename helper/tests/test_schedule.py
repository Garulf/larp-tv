from larp_tv.schedule import Schedule
from larp_tv.youtube import Item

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
