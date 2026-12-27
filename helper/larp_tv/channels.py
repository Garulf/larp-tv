"""The channel list: a text file with one `Name = address` a line."""

import os
import re
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

HOSTS = {"youtube.com", "www.youtube.com", "m.youtube.com", "music.youtube.com"}
HANDLE = re.compile(r"@[\w.\-·]{3,30}")
CHANNEL_PATH = re.compile(r"/(@[^/]+|channel/[\w-]+|c/[^/]+|user/[^/]+)")
PLEX = re.compile(r"plex\s+(show|movie)s?\s*(?::(.*))?", re.IGNORECASE)
VIDEO_ID = re.compile(r"[\w-]{11}")
STARTER = """\
# One channel a line: Name = address. The address is a @handle or the link of a YouTube
# channel, playlist or video. The name can be left out. Lines that start with # are skipped.
# These are in the YouTube app on the phone in the game, to cast to a TV.
# With a Plex server in plex.txt the TVs get channels too: 90s Sitcoms = plex show: Seinfeld, Frasier
# or Movie Night = plex movies: Comedy (a library, genre or collection).
Lofi Girl = @LofiGirl
NASA = @NASA
"""


class BadAddress(ValueError):
    pass


@dataclass(frozen=True)
class Source:
    kind: str  # channel, playlist, video or plex
    url: str  # for plex: "plex show: names" or "plex movies: names"

    @property
    def title(self) -> str:
        """What to call it when nobody gave it a name."""
        if self.kind == "plex":
            kind, wish = plex_wish(self)
            return wish or {"show": "Shows", "movies": "Movies"}[kind]
        return self.url.removeprefix("https://www.youtube.com/")


@dataclass(frozen=True)
class Channel:
    name: str
    source: Source


def plex_wish(source: Source) -> tuple[str, str]:
    """(show or movies, the names asked for)"""
    kind, _, wish = source.url.removeprefix("plex ").partition(":")
    return kind, wish.strip()


def parse_source(text: str) -> Source:
    text = text.strip()
    if match := PLEX.fullmatch(text):
        kind = "show" if match[1].lower() == "show" else "movies"
        wish = " ".join((match[2] or "").split())
        return Source("plex", f"plex {kind}: {wish}" if wish else f"plex {kind}")
    if re.fullmatch(r"[\w.\-·]{3,30}", text):
        text = "@" + text
    if HANDLE.fullmatch(text):
        return Source("channel", f"https://www.youtube.com/{text}")
    parts = urlsplit(text if "://" in text else "https://" + text)
    query = parse_qs(parts.query)
    if parts.scheme not in ("http", "https"):
        raise BadAddress("not a YouTube address")
    if parts.hostname == "youtu.be":
        return _video(parts.path.strip("/"))
    if parts.hostname not in HOSTS:
        raise BadAddress("not a YouTube address")
    if match := CHANNEL_PATH.match(parts.path):
        return Source("channel", f"https://www.youtube.com/{match[1]}")
    if parts.path == "/playlist" and re.fullmatch(r"[\w-]+", query.get("list", [""])[0]):
        return Source("playlist", f"https://www.youtube.com/playlist?list={query['list'][0]}")
    if parts.path == "/watch":
        return _video(query.get("v", [""])[0])
    if match := re.match(r"/(?:live|shorts|embed)/([^/]+)", parts.path):
        return _video(match[1])
    raise BadAddress("not a channel, playlist or video")


def _video(video_id: str) -> Source:
    if not VIDEO_ID.fullmatch(video_id):
        raise BadAddress("not a video link")
    return Source("video", f"https://www.youtube.com/watch?v={video_id}")


def clean_name(name: str) -> str:
    return " ".join(name.replace("=", " ").split())[:60].lstrip("#").strip()


class ChannelFile:
    def __init__(self, path: Path):
        self.path = path

    def load(self) -> list[Channel]:
        if not self.path.exists():
            self._write(STARTER)
        channels: list[Channel] = []
        for line in self._text().splitlines():
            channel = _parse_line(line)
            if channel and all(channel.source != known.source for known in channels):
                channels.append(channel)
        return channels

    def find(self, url: str) -> Channel | None:
        return next((c for c in self.load() if c.source.url == url), None)

    def add(self, name: str, source: Source) -> None:
        if self.find(source.url):
            return
        text = self._text()
        if text and not text.endswith("\n"):
            text += "\n"
        self._write(f"{text}{clean_name(name) or source.url} = {source.url}\n")

    def remove(self, url: str) -> None:
        lines = self._text().splitlines(keepends=True)
        kept = [line for line in lines if not ((c := _parse_line(line)) and c.source.url == url)]
        self._write("".join(kept))

    def _text(self) -> str:
        return self.path.read_text(encoding="utf-8", errors="replace")

    def _write(self, text: str) -> None:
        self.path.parent.mkdir(parents=True, exist_ok=True)
        draft = self.path.with_name(self.path.name + ".new")
        draft.write_text(text, encoding="utf-8")
        os.replace(draft, self.path)


def _parse_line(line: str) -> Channel | None:
    line = line.strip()
    if not line or line.startswith("#"):
        return None
    name, separator, address = line.partition(" = ")
    try:
        source = parse_source(address if separator else line)
    except BadAddress:
        return None
    return Channel(clean_name(name) if separator else source.title, source)
