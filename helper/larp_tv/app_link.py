"""YouTube's own app on a real phone, linked to the game that runs."""

import logging
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

from .dial import SEARCH_PORT, Dial
from .lounge import YOUTUBE, Lounge
from .receiver import Receiver

log = logging.getLogger("larp-tv")


@dataclass(frozen=True)
class AppSettings:
    screen: Path  # the file that makes this the same TV each time
    name: str
    port: int = 0  # for the cast icon, 0 to leave that out
    youtube: str = YOUTUBE
    search_port: int = SEARCH_PORT


class AppLink:
    def __init__(self, settings: AppSettings, tell: Callable[..., None], linked: Callable[[list[str]], None]):
        self._settings = settings
        self._lounge = Lounge(settings.screen, settings.name, lambda *message: self.receiver.hear(*message), settings.youtube)
        self.receiver = Receiver(tell, self._lounge.say, linked)
        self._dial: Dial | None = None

    def start(self) -> None:
        self._lounge.start()
        if not self._settings.port:
            return
        try:
            self._dial = Dial(self._settings.name, self._settings.port, self._let_in, self._settings.search_port)
            self._dial.start()
        except OSError as reason:
            log.warning("the TV won't be behind the cast icon: %s", reason)

    def stop(self) -> None:
        if self._dial:
            self._dial.stop()
        self._lounge.stop()

    def code(self) -> str:
        """For "Link with TV code" in the app. Raises OSError or NoAnswer."""
        return self._lounge.code()

    def _let_in(self, code: str) -> None:
        try:
            self._lounge.register(code)
        except Exception as reason:  # on a thread of its own, for a phone that is already gone when this fails
            log.warning("the phone that chose this TV could not be let in: %s", reason)
