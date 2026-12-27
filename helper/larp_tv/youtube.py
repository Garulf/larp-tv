"""What is on a YouTube channel, asked through yt-dlp."""

import json
import subprocess
import threading
from concurrent.futures import ThreadPoolExecutor
from urllib.request import urlopen

from .channels import Source
from .stream import Cancelled, Input, Item, LookupFailed, Stream

# HLS first: YouTube often answers 403 to the plain addresses, and those take longer to start.
FORMAT = "/".join(
    [
        "b[height<=720][protocol*=m3u8]",
        "bv*[height<=720][protocol*=m3u8]+ba[protocol*=m3u8]",
        "b[height<=720]",
        "bv*[height<=720]+ba",
        "b",
    ]
)
UPLOADS = 30
LOOKUP_SECONDS = 60
PICTURE = "https://i.ytimg.com/vi/{}/mqdefault.jpg"
PICTURE_SECONDS = 10


class YouTube:
    """One viewer's lookups. cancel() ends the ones that are running and refuses new ones."""

    def __init__(self, command: tuple[str, ...] = ("yt-dlp",)):
        self._command = command
        self._running: set[subprocess.Popen] = set()
        self._lock = threading.Lock()
        self._cancelled = False

    def cancel(self) -> None:
        with self._lock:
            self._cancelled = True
            for process in self._running:
                process.kill()

    def live(self, source: Source) -> Stream | None:
        """The channel's live stream, or None when it is not live."""
        try:
            stream = self.stream(f"{source.url}/live")
        except LookupFailed:
            return None
        return stream if stream.live else None

    def stream(self, url: str) -> Stream:
        return read_stream(self._ask("-f", FORMAT, "-S", "vcodec:h264", url))

    def items(self, source: Source) -> list[Item]:
        """What is live comes first."""
        if source.kind == "video":
            return read_items({"entries": [self._ask("--flat-playlist", "--ignore-no-formats-error", source.url)]})
        if source.kind == "playlist":
            return read_items(self._list(source.url))
        with ThreadPoolExecutor() as lookups:
            videos, streams = lookups.map(self._tab, (f"{source.url}/videos", f"{source.url}/streams"))
        return [item for item in streams if item.is_live] + (videos or [item for item in streams if not item.is_live])

    def _tab(self, url: str) -> list[Item]:
        try:
            return read_items(self._list(url))
        except LookupFailed:
            return []

    def name(self, source: Source) -> str:
        """What YouTube calls it. Raises LookupFailed when it does not exist."""
        if source.kind == "video":
            info = self._ask("--flat-playlist", "--ignore-no-formats-error", source.url)
            return info.get("title") or source.url
        info = self._ask("--flat-playlist", "--playlist-end", "1", source.url)
        return info.get("channel" if source.kind == "channel" else "title") or info.get("title") or source.url

    def picture(self, item: Item) -> bytes:
        """The preview picture's file."""
        try:
            with urlopen(item.picture, timeout=PICTURE_SECONDS) as answer:
                return answer.read()
        except (OSError, ValueError):
            raise LookupFailed("YouTube gave no picture") from None

    def _list(self, url: str) -> dict:
        return self._ask("--flat-playlist", "--playlist-end", str(UPLOADS), url)

    def _ask(self, *arguments: str) -> dict:
        *options, url = arguments
        command = [*self._command, "--ignore-config", "--no-warnings", "-J", *options, "--", url]
        with self._lock:
            if self._cancelled:
                raise Cancelled
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self._running.add(process)
        try:
            out, err = process.communicate(timeout=LOOKUP_SECONDS)
        except subprocess.TimeoutExpired:
            process.kill()
            process.communicate()
            raise LookupFailed("YouTube did not answer in time") from None
        finally:
            with self._lock:
                self._running.discard(process)
        if self._cancelled:
            raise Cancelled
        if process.returncode:
            raise LookupFailed(last_error(err.decode(errors="replace")))
        info = json.loads(out)
        if not isinstance(info, dict):
            raise LookupFailed("nothing found")
        return info


def guest(url: str) -> Item:
    """A video from outside the channels, of which only the address is known."""
    return Item(url, "", 0, PICTURE.format(url.rpartition("=")[2]))


def last_error(text: str) -> str:
    lines = [line for line in text.splitlines() if line.startswith("ERROR:")]
    return lines[-1].removeprefix("ERROR:").strip() if lines else "yt-dlp failed"


def read_items(info: dict) -> list[Item]:
    return [
        Item(
            f"https://www.youtube.com/watch?v={entry['id']}",
            entry.get("title") or "",
            float(entry.get("duration") or 0),
            PICTURE.format(entry["id"]),
        )
        for entry in info.get("entries") or []
        if entry
        and (entry.get("duration") or entry.get("live_status") == "is_live")
        and entry.get("availability") in (None, "public", "unlisted")
    ]


def read_stream(info: dict) -> Stream:
    formats = [f for f in info.get("requested_formats") or [info] if f.get("url")]
    video = next((f for f in formats if f.get("vcodec") != "none"), None)
    audio = next((f for f in formats if f.get("acodec") != "none"), None)
    if not video:
        raise LookupFailed("this video has no picture")
    picture = _input(video)
    return Stream(
        title=info.get("title") or "",
        live=info.get("live_status") == "is_live",
        video=picture,
        audio=picture if audio is video else audio and _input(audio),
        duration=float(info.get("duration") or 0),
        by=info.get("channel") or info.get("uploader") or "",
    )


def _input(chosen: dict) -> Input:
    agent = (chosen.get("http_headers") or {}).get("User-Agent", "Mozilla/5.0")
    return Input(chosen["url"], agent, "m3u8" in (chosen.get("protocol") or ""))
