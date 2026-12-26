"""What is on a Plex server: the programmes of a channel, and where to read each one."""

import difflib
import json
import re
import uuid
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen

from .channels import Source, plex_wish
from .stream import Cancelled, Input, Item, LookupFailed, Stream

ANSWER_SECONDS = 15
WIDEST = 1920
GOOD = 7  # out of 10
HDR = {"smpte2084", "arib-std-b67"}
VIDEO, AUDIO, SUBTITLES = 1, 2, 3  # Plex's stream types
LEAN = {
    "excludeElements": "Media,Image,UltraBlurColors,Genre,Role,Director,Writer,Country,Guid",
    "excludeFields": "summary,tagline",
}
# Plex converts for a kind of player it knows. A browser gets H.264 without HDR.
PLAYER = {"X-Plex-Client-Identifier": "larp-tv", "X-Plex-Product": "larp-tv", "X-Plex-Platform": "Chrome"}
FILE_NAME = re.compile(r"\S+\.S\d+E\d+\.\S+", re.IGNORECASE)  # the title of an episode Plex knows nothing about
CONVERT = "/video/:/transcode/universal/"


@dataclass(frozen=True)
class Library:
    """How Plex numbers and filters one of its two kinds of video library."""

    type: str
    programme: int
    genre_filter: str


LIBRARIES = {"show": Library("show", 4, "show.genre"), "movies": Library("movie", 1, "genre")}


@dataclass(frozen=True)
class Shelf:
    """Programmes that can be asked for by one name."""

    name: str
    path: str
    query: tuple[tuple[str, str | int], ...] = ()
    pick_good: bool = False


class Plex:
    """One viewer's lookups. cancel() refuses new ones."""

    def __init__(self, settings: Path):
        self._settings = settings
        self._cancelled = False

    def cancel(self) -> None:
        self._cancelled = True

    def name(self, source: Source) -> str:
        """What to call the channel. Raises LookupFailed when Plex has nothing for it."""
        if not self.items(source):
            raise LookupFailed("Plex has nothing to play for it")
        return source.title

    def items(self, source: Source) -> list[Item]:
        kind, wish = plex_wish(source)
        found = {
            entry["ratingKey"]: _item(entry)
            for shelf in self._chosen(kind, wish)
            for entry in self._on_shelf(shelf)
            if entry.get("duration")
        }
        return list(found.values())

    def stream(self, url: str, start: float) -> Stream:
        """Where to read a programme from `start` on. Watching it this way leaves no trace in Plex."""
        entry = self._ask(url)["Metadata"][0]
        media = entry["Media"]
        plain = next((m["Part"][0] for m in media if _fits(m["Part"][0])), None)
        sounds = [s for s in (plain or media[0]["Part"][0]).get("Stream", []) if s["streamType"] == AUDIO]
        session = str(uuid.uuid4())
        both = self._input(quote(plain["key"])) if plain else self._converted(url, start, session)
        return Stream(
            title=_item(entry).title,
            live=False,
            video=both,
            audio=both if sounds else None,
            duration=entry["duration"] / 1000,
            audio_track=next((n for n, sound in enumerate(sounds) if plain and sound.get("selected")), 0),
            even_loudness=True,
            finished=(lambda: None) if plain else (lambda: self._end(session)),
        )

    def picture(self, item: Item) -> bytes:
        """The preview picture's file, made small by Plex."""
        if not item.picture:
            raise LookupFailed("Plex has no picture for it")
        return self._fetch("/photo/:/transcode", {"url": item.picture, "width": 320, "height": 180, "minSize": 1})

    def _converted(self, url: str, start: float, session: str) -> Input:
        wish = {
            "path": url,
            "mediaIndex": 0,
            "partIndex": 0,
            "protocol": "http",
            "offset": int(start),
            "fastSeek": 1,
            "directPlay": 0,
            "directStream": 1,
            "subtitles": "burn",
            "videoResolution": "1280x720",
            "maxVideoBitrate": 8000,
            "videoQuality": 100,
            "session": session,
            **PLAYER,
        }
        self._ask(f"{CONVERT}decision", wish)  # without it Plex may refuse to start
        return self._input(f"{CONVERT}start?{urlencode(wish)}", begins_at=int(start))

    def _end(self, session: str) -> None:
        self._fetch(f"{CONVERT}stop", {"session": session})

    def _input(self, path: str, begins_at: float = 0) -> Input:
        address, token = self._server()
        return Input(address + path, "", False, secret_header=f"X-Plex-Token: {token}", begins_at=begins_at)

    def _chosen(self, kind: str, wish: str) -> list[Shelf]:
        library = LIBRARIES[kind]
        sections = [s for s in self._ask("/library/sections").get("Directory", []) if s["type"] == library.type]
        everything = [_whole(section, library) for section in sections]
        if not wish:
            return everything
        named = [*everything, *(shelf for section in sections for shelf in self._shelves(section, library))]
        return list(_find(kind, wish, named))

    def _shelves(self, section: dict, library: Library) -> Iterator[Shelf]:
        base = f"/library/sections/{section['key']}"
        if library.type == "show":
            for show in self._ask(f"{base}/all", {"type": 2, **LEAN}).get("Metadata", []):
                yield Shelf(show["title"], _episodes(show))
        for collection in self._ask(f"{base}/collections").get("Metadata", []):
            yield Shelf(collection["title"], f"/library/collections/{collection['ratingKey']}/children")
        for genre in self._ask(f"{base}/genre").get("Directory", []):
            query = (("type", library.programme), (library.genre_filter, genre["key"]))
            yield Shelf(genre["title"], f"{base}/all", query, pick_good=library.type == "movie")

    def _on_shelf(self, shelf: Shelf) -> list[dict]:
        entries = list(self._programmes(shelf.path, dict(shelf.query)))
        return (shelf.pick_good and list(filter(_is_good, entries))) or entries

    def _programmes(self, path: str, query: dict) -> Iterator[dict]:
        for entry in self._ask(path, {**query, **LEAN}).get("Metadata", []):
            if entry.get("type") in ("show", "season"):
                yield from self._programmes(_episodes(entry), {})
            else:
                yield entry

    def _ask(self, path: str, query: dict | None = None) -> dict:
        if self._cancelled:
            raise Cancelled
        answer = self._fetch(path, query or {})
        if self._cancelled:
            raise Cancelled
        try:
            return json.loads(answer)["MediaContainer"]
        except (ValueError, KeyError, TypeError):
            raise LookupFailed("the address in plex.txt does not answer like a Plex server") from None

    def _fetch(self, path: str, query: dict) -> bytes:
        address, token = self._server()
        headers = {**PLAYER, "X-Plex-Token": token, "Accept": "application/json"}
        try:
            with urlopen(Request(f"{address}{path}?{urlencode(query)}", headers=headers), timeout=ANSWER_SECONDS) as answer:
                return answer.read()
        except HTTPError as reason:
            if reason.code in (401, 403):
                raise LookupFailed("Plex refused the token in plex.txt") from None
            raise LookupFailed(f"Plex answered with error {reason.code}") from None
        except (URLError, OSError, ValueError):
            raise LookupFailed("Plex did not answer") from None

    def _server(self) -> tuple[str, str]:
        try:
            lines = self._settings.read_text(encoding="utf-8").splitlines()
        except OSError:
            raise LookupFailed(f"there is no {self._settings.name} with the server's address and token") from None
        settings = {name.strip(): value.strip() for name, _, value in (line.partition("=") for line in lines)}
        if not settings.get("address") or not settings.get("token"):
            raise LookupFailed(f"{self._settings.name} needs a line with address = and one with token =")
        return settings["address"].rstrip("/"), settings["token"]


def _find(kind: str, wish: str, shelves: list[Shelf]) -> Iterator[Shelf]:
    """The shelves named in a list with commas. The names may hold commas too, so the longest that fits wins."""
    words = wish.split(",")
    while words:
        for count in range(len(words), 0, -1):
            wanted = _letters(",".join(words[:count]))
            if found := [shelf for shelf in shelves if _letters(shelf.name) == wanted]:
                break
        else:
            raise LookupFailed(_unknown(kind, words[0].strip(), shelves))
        yield from found
        words = words[count:]


def _unknown(kind: str, name: str, shelves: list[Shelf]) -> str:
    known = {_letters(shelf.name): shelf.name for shelf in shelves}
    close = difflib.get_close_matches(_letters(name), known, n=3)
    guess = f". Did you mean {' or '.join(known[letters] for letters in close)}?" if close else ""
    return f'Plex has no {kind} called "{name}"{guess}'


def _letters(name: str) -> str:
    return "".join(filter(str.isalnum, name.casefold().replace("&", "and"))) or name.strip()


def _whole(section: dict, library: Library) -> Shelf:
    return Shelf(section["title"], f"/library/sections/{section['key']}/all", (("type", library.programme),))


def _episodes(entry: dict) -> str:
    return f"/library/metadata/{entry['ratingKey']}/{'children' if entry['type'] == 'season' else 'allLeaves'}"


def _item(entry: dict) -> Item:
    title = entry["title"]
    if show := entry.get("grandparentTitle"):
        title = "" if FILE_NAME.fullmatch(title) else f" {title}"
        title = f"{show} S{entry.get('parentIndex', 0):02}E{entry.get('index', 0):02}{title}"
    elif year := entry.get("year"):
        title = title if re.search(r"\(\d{4}\)$", title) else f"{title} ({year})"
    # A film's thumb is its poster, which is upright. An episode's is a scene from it.
    pictures = ("thumb", "art") if entry.get("type") == "episode" else ("art", "thumb")
    picture = next((entry[kind] for kind in pictures if entry.get(kind)), "")
    return Item(f"/library/metadata/{entry['ratingKey']}", title, entry.get("duration", 0) / 1000, picture)


def _is_good(film: dict) -> bool:
    """Critics and viewers both have to like it: either alone lets a lot of bad films through."""
    return min(film.get("rating", 0), film.get("audienceRating", 0)) >= GOOD


def _fits(part: dict) -> bool:
    """Whether ffmpeg can show it in the game as it is: no 4K, no HDR and no subtitles to draw."""
    streams = part.get("Stream", [])
    picture = next((s for s in streams if s["streamType"] == VIDEO), {})
    hdr = picture.get("colorTrc") in HDR or picture.get("DOVIPresent")
    subtitled = any(s["streamType"] == SUBTITLES and s.get("selected") for s in streams)
    return bool(picture) and picture.get("width", 0) <= WIDEST and not hdr and not subtitled
