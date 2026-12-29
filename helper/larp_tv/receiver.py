"""What YouTube's own app on a real phone does with the TV in the game: its queue, and who is told what."""

import json
import logging
import re
import secrets
import threading
import time
from collections.abc import Callable
from dataclasses import dataclass, replace

WATCH = "https://www.youtube.com/watch?v="
VIDEO = re.compile(r"[\w-]{6,20}", re.ASCII)
STATES = {"none": -1, "playing": 1, "paused": 2, "loading": 3}  # as YouTube numbers them
DRIFT_SECONDS = 2.5  # the app counts along by itself; it is told when it would be wrong by more


def videos(listed: str | None) -> list[str]:
    return [one for one in (listed or "").split(",") if VIDEO.fullmatch(one)]


log = logging.getLogger("larp-tv")

Say = Callable[..., None]


@dataclass(frozen=True)
class Playing:
    """What the TV shows of what was cast to it."""

    state: str = "none"
    position: float = 0
    duration: float = 0
    volume: int = 0
    video: str = ""  # YouTube's id


class Receiver:
    """TELL gives the TV a command: play VIDEO SECONDS, pause, resume, seek SECONDS, stop or volume PERCENT.

    SAY sends messages to the app. LINKED gets the names of the phones that are linked, whenever that changes.
    """

    def __init__(self, tell: Callable[..., None], say: Say, linked: Callable[[list[str]], None]):
        self._tell, self._say, self._linked = tell, say, linked
        self._lock = threading.RLock()
        self._queue: list[str] = []
        self._index = 0
        self._list = ""
        self._playing, self._told_at = Playing(), 0.0
        self._asked = ""  # the video the TV was told to play and does not show yet
        self._phones: dict[str, str] = {}
        self._nonce = ""

    def hear(self, name: str, content: dict) -> None:
        """A message from the app."""
        with self._lock:
            match name:
                case "loungeStatus":
                    self._greet(content)
                case "setPlaylist":
                    self._set_queue(content)
                case "updatePlaylist":
                    self._update_queue(content)
                case "next":
                    self._go(1)
                case "previous":
                    self._go(-1)
                case "play":
                    self._tell("resume")
                case "pause":
                    self._tell("pause")
                case "seekTo":
                    self._tell("seek", int(float(content["newTime"])))
                case "stopVideo":
                    self._stop()
                case "setVolume":
                    self._tell("volume", min(100, max(0, int(float(content["volume"])))))
                case "getVolume":
                    self._say(self._volume())
                case "getNowPlaying":
                    self._say(self._now_playing())

    def show(self, playing: Playing) -> None:
        """The TV says what it shows, about once a second."""
        with self._lock:
            before, now = self._playing, time.monotonic()
            if self._asked and playing.video != self._asked:
                return  # from before it was told
            self._asked = ""
            expected = before.position + (now - self._told_at if before.state == "playing" else 0)
            self._playing = playing
            if playing.video != before.video:
                self._follow(playing.video)
                self._say(self._now_playing(), self._state(), self._neighbours())
            elif playing.state != before.state or playing.duration != before.duration:
                self._say(self._now_playing(), self._state())
            elif playing.video and abs(playing.position - expected) > DRIFT_SECONDS:
                self._say(self._state())
            else:
                self._playing = replace(playing, position=before.position)
                now = self._told_at
            self._told_at = now
            if playing.volume != before.volume:
                self._say(self._volume())

    @property
    def in_use(self) -> bool:
        """Also when the phone is out of reach and what it cast still plays."""
        return bool(self._phones or self._playing.video)

    def refused(self) -> None:
        """No TV could play it."""
        with self._lock:
            self._asked = ""
            self._playing = replace(self._playing, state="none", video="")
            self._say(self._now_playing(), self._state())

    def goes_on_after(self, video: str) -> bool:
        """VIDEO has ended. True when the next one in the queue has been started."""
        with self._lock:
            if video != self._current or self._index + 1 >= len(self._queue):
                return False
            self._go(1)
            return True

    @property
    def _current(self) -> str:
        return self._queue[self._index] if self._index < len(self._queue) else ""

    def _greet(self, content: dict) -> None:
        devices = json.loads(content.get("devices") or "[]")
        phones = {
            d["id"]: d.get("name") or d.get("clientName") or "A phone" for d in devices if d.get("type") == "REMOTE_CONTROL"
        }
        event = json.loads(content.get("connectionEventDetails") or "{}")
        left = self._phones.keys() - phones.keys()
        came = phones.keys() - self._phones.keys()
        self._phones = phones
        if came or left:
            self._linked(list(phones.values()))
        if came:
            log.info("YouTube's app is linked")
        if left:
            log.info("a phone left YouTube's app: by hand %s", event.get("ui"))
        if left and not phones and str(event.get("ui")).lower() == "true":  # disconnected by hand, not asleep or out of reach
            self._stop()
        self._say(
            self._neighbours(), self._now_playing(), self._state(), ("onAutoplayModeChanged", {"autoplayMode": "UNSUPPORTED"})
        )

    def _set_queue(self, content: dict) -> None:
        video = next(iter(videos(content.get("videoId"))), "")
        if not video:
            return self._stop()
        queue = videos(content.get("videoIds")) or [video]
        index = int(content.get("currentIndex") or 0)
        if index >= len(queue) or queue[index] != video:
            queue = queue if video in queue else [video]
            index = queue.index(video)
        same = video == self._current and video in (self._playing.video, self._asked)
        self._queue, self._index, self._list = queue, index, content.get("listId") or ""
        if same:
            return self._say(self._now_playing(), self._neighbours())
        self._play(float(content.get("currentTime") or 0))

    def _update_queue(self, content: dict) -> None:
        current = self._current
        queue = videos(content.get("videoIds"))
        self._list = content.get("listId") or ""
        if current not in queue:
            return self._stop()
        self._queue, self._index = queue, queue.index(current)
        self._say(self._now_playing(), self._neighbours())

    def _go(self, way: int) -> None:
        if 0 <= self._index + way < len(self._queue):
            self._index += way
            self._play(0)

    def _play(self, seconds: float) -> None:
        video = self._current
        self._asked, self._nonce = video, secrets.token_urlsafe(12)
        self._playing = replace(self._playing, state="loading", position=seconds, duration=0, video=video)
        self._tell("play", WATCH + video, int(seconds))
        self._say(self._now_playing(), self._state(), self._neighbours())

    def _stop(self) -> None:
        self._queue, self._index, self._asked = [], 0, ""
        self._tell("stop")

    def _follow(self, video: str) -> None:
        """The TV shows something the app did not ask for: from the phone in the game, or nothing any more."""
        if video != self._current:
            self._queue, self._index, self._list = [video] if video else [], 0, ""
            self._nonce = secrets.token_urlsafe(12)

    def _state(self) -> tuple[str, dict]:
        return "onStateChange", self._times()

    def _times(self) -> dict:
        now = self._playing
        end = round(now.duration, 3)
        return {
            "state": STATES[now.state],
            "currentTime": round(now.position, 3),
            "duration": end,
            "loadedTime": end,
            "seekableStartTime": 0,
            "seekableEndTime": end,
            "cpn": self._nonce,
        }

    def _now_playing(self) -> tuple[str, dict]:
        if not self._playing.video:
            return "nowPlaying", {}
        listed = {"listId": self._list, "currentIndex": self._index} if self._list else {}
        return "nowPlaying", {**self._times(), "videoId": self._playing.video, **listed}

    def _neighbours(self) -> tuple[str, dict]:
        return "onHasPreviousNextChanged", {"hasPrevious": self._index > 0, "hasNext": self._index + 1 < len(self._queue)}

    def _volume(self) -> tuple[str, dict]:
        return "onVolumeChanged", {"volume": self._playing.volume, "muted": False}
