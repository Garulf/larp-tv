"""What YouTube and Plex give the rest: programmes and where to read them."""

from dataclasses import dataclass


class LookupFailed(Exception):
    pass


class Cancelled(Exception):
    pass


@dataclass(frozen=True)
class Item:
    url: str
    title: str
    duration: float


@dataclass(frozen=True)
class Input:
    url: str
    user_agent: str
    playlist: bool


@dataclass(frozen=True)
class Stream:
    title: str
    live: bool
    video: Input
    audio: Input | None  # the same input as the video when one stream holds both
    duration: float = 0  # 0 when it has no end yet
