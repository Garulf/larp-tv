"""What YouTube and Plex give the rest: programmes and where to read them."""

from collections.abc import Callable
from dataclasses import dataclass


class LookupFailed(Exception):
    pass


class Cancelled(Exception):
    pass


@dataclass(frozen=True)
class Item:
    url: str
    title: str
    duration: float  # 0 when it is live
    picture: str = ""  # the address of its preview picture

    @property
    def is_live(self) -> bool:
        return not self.duration


@dataclass(frozen=True)
class Input:
    url: str
    user_agent: str
    playlist: bool
    secret_header: str = ""  # kept out of the command line, where every program can read it
    begins_at: float = 0  # how far into the programme its first picture is


@dataclass(frozen=True)
class Stream:
    title: str
    live: bool
    video: Input
    audio: Input | None  # the same input as the video when one stream holds both
    duration: float = 0  # 0 when it has no end yet
    by: str = ""  # whose video it is
    audio_track: int = 0
    even_loudness: bool = False  # films are far quieter than YouTube
    finished: Callable[[], None] = lambda: None  # to be called when nobody reads it any more
