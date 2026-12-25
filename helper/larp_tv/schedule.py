"""A channel that is not live plays its uploads in turn, on a clock that also runs while nobody watches."""

from .youtube import Item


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

    def upcoming(self) -> Item:
        return self.items[(self._index + 1) % len(self.items)]
