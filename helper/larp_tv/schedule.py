"""A channel that is not live plays its programmes in turn, on a clock that also runs while nobody watches."""

import hashlib

from .stream import Item

WEEK_SECONDS = 7 * 24 * 3600
PLANNED_SECONDS = 6 * 3600


class Schedule:
    def __init__(self, items: list[Item], now: float):
        if not items:
            raise ValueError("a schedule needs items")
        self.items = items
        self._index = 0
        self._began = now

    def on_air(self, now: float) -> tuple[Item, float]:
        """The item playing now and how far into it the channel is."""
        while now - self._began >= self.items[self._index].duration:
            self._began += self.items[self._index].duration
            self._index = (self._index + 1) % len(self.items)
        return self.items[self._index], max(0.0, now - self._began)

    def skip(self, now: float) -> None:
        self._index = (self._index + 1) % len(self.items)
        self._began = now

    def play(self, item: Item, now: float) -> None:
        """Starts ITEM now. What comes after it in the schedule follows."""
        found = next((n for n, known in enumerate(self.items) if known.url == item.url), None)
        if found is None:
            found = self._index + 1
            self.items.insert(found, item)
        self._index, self._began = found, now

    def upcoming(self) -> Item:
        return self.items[(self._index + 1) % len(self.items)]


def by_the_clock(items: list[Item], name: str, now: float) -> Schedule:
    """A random order that the name and the date decide, so that it is the same after a restart.

    Everything plays once a round, in a new order each round. The rounds start over every week.
    """
    week, into_week = divmod(now, WEEK_SECONDS)
    number, into_round = divmod(into_week, sum(item.duration for item in items))
    rounds: list[Item] = []
    while sum(item.duration for item in rounds) < into_round + PLANNED_SECONDS:
        rounds += _round(items, f"{name}|{week:.0f}", int(number))
        number += 1
    return Schedule(rounds, now - into_round)


def _round(items: list[Item], seed: str, number: int) -> list[Item]:
    order, before = _shuffled(items, f"{seed}|{number}"), _shuffled(items, f"{seed}|{number - 1}")
    if len(order) > 2 and order[0] == before[-1]:
        order[:2] = order[1], order[0]
    return order


def _shuffled(items: list[Item], seed: str) -> list[Item]:
    return sorted(items, key=lambda item: hashlib.sha256(f"{seed}|{item.url}".encode()).digest())
