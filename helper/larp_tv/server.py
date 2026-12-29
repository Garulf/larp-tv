"""Talks to the plugin in the game.

The plugin connects, says HELLO and sends one command a line:
  list | tune GENERATION URL | stop GENERATION | next GENERATION | add TEXT | remove URL
  videos URL | cast GENERATION SECONDS VIDEO URL | pictures VIDEO...
  casting STATE POSITION DURATION VOLUME [VIDEO] | refused | code
URL is a channel's address and VIDEO that of a video on it. Each "pictures" replaces the one before.
"cast" plays that one video from SECONDS on. To pause, the plugin says "stop", and casts again to go on.
A video that YouTube's own app sent is cast with its own address as URL. For the app the plugin says about once a second what
the TV shows of a cast ("casting", STATE is none, loading, playing or paused), and that no TV is near for what was sent
("refused"). "code" asks for a code to link the app with.
It gets messages: a header (type, generation, length) and the content.
  L  the channels, one a line: url TAB name        S  a status line for the menu
  V  what a channel has to choose from: its url, then a line for each programme, VIDEO TAB seconds TAB title (0 seconds: live),
     or one line with "!" and why there is nothing
  E  a cast is over: nothing when the video ended, or why it could not be played
  C  a command from YouTube's app, words split by TABs: play VIDEO SECONDS | pause | resume | seek SECONDS | stop |
     volume PERCENT, and what the helper has found out about a video that the app sent: about VIDEO SECONDS WHOSE TITLE
  K  how the link to the app stands, two lines: the linked phones, and the code or "!" and why there is none
  P  a preview picture: VIDEO, a line break, and 384 x 216 pixels of BGRA, or nothing when it has none
  T  a tick: SOUND_BYTES of s16le stereo, then PICTURE_BYTES of RGBA
A tick or status of an older generation than the plugin's last tune or stop is dropped there.
"""

import argparse
import contextlib
import logging
import socket
import struct
import threading
import time
from collections.abc import Callable
from concurrent.futures import Future, ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

from .app_link import AppLink, AppSettings
from .catalogue import Catalogue
from .channels import BadAddress, Channel, ChannelFile, Source, parse_source
from .decoder import FPS, Decoder, Stalled
from .lounge import NoAnswer
from .player import Showing
from .plex import Plex
from .receiver import WATCH, Playing
from .schedule import PLANNED_SECONDS, Schedule, by_the_clock
from .stream import Cancelled, Item, LookupFailed, Stream
from .youtube import YouTube, guest

HELLO = b"larp-tv 1"
PORT = 47610
HEADER = struct.Struct("<4sII")
LIST, STATUS, TICK, VIDEOS, PICTURE, ENDED, COMMAND, LINK = (bytes([kind, 0, 0, 0]) for kind in b"LSTVPECK")
MAX_LINE = 4096
FAILURES = 3
PICTURES_AT_ONCE = 4
READY_SECONDS = 10  # how long before the end of a programme the next one is started
WAITING_SECONDS = 0.8  # the end of a video is still in the game when the helper has sent it
KEPT_SECONDS = 3 * 3600  # YouTube's addresses of a video work for about six hours

log = logging.getLogger("larp-tv")


def plain(text: str) -> str:
    """One line without emoji, which the game's menu can't draw."""
    kept = "".join(c for c in text if ord(c) < 0x10000 and c not in "\u200d\ufe0e\ufe0f")
    return " ".join(kept.split())


class Stations:
    """Each channel's schedule, kept between visits so that coming back finds it further on."""

    def __init__(self):
        self._schedules: dict[str, tuple[float, Schedule]] = {}

    def get(self, url: str) -> Schedule | None:
        made, schedule = self._schedules.get(url, (0.0, None))
        return schedule if schedule and time.time() - made < PLANNED_SECONDS else None

    def keep(self, url: str, schedule: Schedule) -> None:
        self._schedules[url] = (time.time(), schedule)


class LastCast:
    """Where the video that was cast last can be read, so that it goes on at once after a pause or a jump."""

    def __init__(self):
        self._url, self._found, self._stream = "", 0.0, None

    def get(self, url: str) -> Stream | None:
        return self._stream if url == self._url and time.time() - self._found < KEPT_SECONDS else None

    def keep(self, url: str, stream: Stream) -> None:
        self._url, self._found, self._stream = url, time.time(), stream


@dataclass(frozen=True)
class Cast:
    """One video from the phone, to be played from OFFSET on."""

    item: Item
    offset: float
    last: LastCast
    goes_on: Callable[[], bool] = lambda: False  # when it has ended: True if the next of the app's queue follows
    is_guest: bool = False  # sent by YouTube's app


class Broadcast:
    """One channel, or one video cast from it, on the air for one viewer until stop()."""

    def __init__(
        self,
        channel: Channel,
        stations: Stations,
        catalogue: Catalogue,
        youtube: YouTube,
        plex: Plex,
        send: Callable[..., None],
        status: Callable[[str], None],
        cast: Cast | None = None,
    ):
        self._channel, self._stations, self._youtube, self._plex = channel, stations, youtube, plex
        self._catalogue, self._cast = catalogue, cast
        self._send, self._status = send, status
        self._stopped = threading.Event()
        self._decoder: Decoder | None = None
        self._lock = threading.Lock()
        self._skip = False
        self._lookups = ThreadPoolExecutor(max_workers=2)
        self._ahead: tuple[str, Future] | None = None
        self._thread = threading.Thread(target=self._run_cast if cast else self._run, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stopped.set()
        self._youtube.cancel()
        self._plex.cancel()
        self._close_decoder()
        threading.Thread(target=self._drop_ahead, daemon=True).start()
        self._lookups.shutdown(wait=False, cancel_futures=True)

    def skip(self) -> None:
        self._skip = True
        self._close_decoder()

    def _close_decoder(self) -> None:
        with self._lock:
            decoder, self._decoder = self._decoder, None
        if decoder:
            decoder.close()

    def _run(self) -> None:
        failures = 0
        try:
            while not self._stopped.is_set() and failures < FAILURES:
                self._status("Tuning in...")
                failures = 0 if self._play_one() else failures + 1
        except (Cancelled, OSError, RuntimeError) as reason:
            if not self._stopped.is_set():
                log.warning("%s: %s", self._channel.name, reason)
                self._status(f"Off the air: {reason}")
        except LookupFailed as reason:
            log.info("%s: %s", self._channel.name, reason)
            self._status(f"Off the air: {reason}")
        else:
            if not self._stopped.is_set():
                self._status("Off the air: the stream could not be played")

    def _run_cast(self) -> None:
        reason = ""
        try:
            self._status("Casting...")
            if not self._play_cast(self._cast):
                reason = "the video could not be played"
        except (Cancelled, LookupFailed, OSError, RuntimeError) as problem:
            reason = str(problem)
        if reason:
            log.info("%s: %s", self._cast.item.title or self._cast.item.url, reason)
        if self._stopped.wait(WAITING_SECONDS if self._cast.is_guest else 0) or self._cast.goes_on():
            return
        with contextlib.suppress(OSError):
            self._send(ENDED, plain(reason).encode())

    def _play_cast(self, cast: Cast) -> bool:
        kept = cast.last.get(cast.item.url)
        if kept and self._show_cast(cast, kept):
            return True
        for _ in range(2):  # YouTube turns an address down now and then. A new one mostly works.
            if self._stopped.is_set() or self._skip:
                break
            stream = self._youtube.stream(cast.item.url)
            cast.last.keep(cast.item.url, stream)
            if self._show_cast(cast, stream):
                return True
        return self._skip

    def _show_cast(self, cast: Cast, stream: Stream) -> bool:
        if cast.is_guest:
            self._send(
                COMMAND,
                "\t".join(("about", cast.item.url, f"{stream.duration:.0f}", plain(stream.by), plain(stream.title))).encode(),
            )
        return self._play(stream, None, 0 if stream.live else cast.offset)

    def _play_one(self) -> bool:
        source, schedule = self._channel.source, None
        if source.kind == "video":
            return self._play(self._youtube.stream(source.url), None, 0)
        if source.kind == "channel":
            live = self._lookups.submit(self._youtube.live, source)
            schedule = self._schedule()
            if stream := live.result():
                return self._play(stream, None, 0)
        else:
            schedule = self._schedule()
        if not schedule:
            raise LookupFailed("it is not live and has no videos")
        return self._play_programmes(schedule)

    def _schedule(self) -> Schedule | None:
        source = self._channel.source
        if schedule := self._stations.get(source.url):
            return schedule
        items = [i for i in self._catalogue.programmes(self._channel, self._youtube, self._plex) if not i.is_live]
        if not items:
            return None
        now = time.time()
        schedule = by_the_clock(items, source.url, now) if self._on_plex else Schedule(items, now)
        self._stations.keep(source.url, schedule)
        return schedule

    @property
    def _on_plex(self) -> bool:
        return self._channel.source.kind == "plex"

    def _stream(self, url: str, offset: float) -> Stream:
        return self._plex.stream(url, offset) if self._on_plex else self._youtube.stream(url)

    def _play_programmes(self, schedule: Schedule) -> bool:
        failures = 0
        while not self._stopped.is_set() and failures < FAILURES:
            item, offset = schedule.on_air(time.time())
            try:
                offset = offset if offset > 5 else 0
                played = self._play(*self._looked_up(item.url, offset), offset, schedule)
                if not played and not self._skip and not self._stopped.is_set():
                    # YouTube turns an address down now and then. A new one mostly works.
                    played = self._play(self._stream(item.url, offset), None, offset, schedule)
            except LookupFailed as reason:
                log.info("%s: %s", item.title, reason)
                played = False
            failures = 0 if played or self._skip else failures + 1
            self._skip = False
            if not self._stopped.is_set():
                schedule.skip(time.time())
                self._status("Next up: " + schedule.on_air(time.time())[0].title)
        return False

    def _looked_up(self, url: str, offset: float) -> tuple[Stream, Decoder | None]:
        with self._lock:
            ahead = self._ahead
            if ahead and ahead[0] == url:
                self._ahead = None
        if ahead and ahead[0] == url:
            return ahead[1].result()
        self._drop_ahead()
        return self._stream(url, offset), None

    def _look_ahead(self, schedule: Schedule) -> None:
        url = schedule.upcoming().url
        self._ahead = (url, self._lookups.submit(self._get_ready, url))

    def _get_ready(self, url: str) -> tuple[Stream, Decoder | None]:
        stream = self._stream(url, 0)
        return stream, Decoder(stream) if self._on_plex else None

    def _drop_ahead(self) -> None:
        with self._lock:
            ahead, self._ahead = self._ahead, None
        if ahead:
            ahead[1].add_done_callback(self._drop)

    def _drop(self, ready: Future) -> None:
        if ready.cancelled() or ready.exception():
            return
        stream, decoder = ready.result()
        if decoder:
            decoder.close()
        self._finish(stream)

    def _play(self, stream: Stream, ready: Decoder | None, offset: float, schedule: Schedule | None = None) -> bool:
        whose = stream.by if self._cast and self._cast.is_guest else self._channel.name
        showing = Showing(plain(stream.title), plain(whose), stream.live, offset, stream.duration)
        try:
            decoder = ready or Decoder(stream, offset, None if self._on_plex else showing)
            return self._show(stream, decoder, offset, schedule)
        finally:
            self._finish(stream)

    def _is_time_for_the_next(self, stream: Stream, position: float) -> bool:
        return not self._on_plex or position > stream.duration - READY_SECONDS

    @staticmethod
    def _finish(stream: Stream) -> None:
        try:
            stream.finished()
        except LookupFailed as reason:
            log.info("%s: %s", stream.title, reason)

    def _show(self, stream: Stream, decoder: Decoder, offset: float, schedule: Schedule | None) -> bool:
        with self._lock:
            self._decoder = decoder
        if self._stopped.is_set():
            self._close_decoder()
            return False
        shown = 0
        try:
            for sound, picture in decoder.ticks():
                if not shown:
                    self._status(("LIVE: " if stream.live else "") + stream.title)
                if schedule and not self._ahead and self._is_time_for_the_next(stream, offset + shown / FPS):
                    self._look_ahead(schedule)
                self._send(TICK, sound, picture)
                shown += 1
        except Stalled as reason:
            log.info("%s: %s", stream.title, reason)
        finally:
            if not shown and not self._stopped.is_set() and not self._skip:
                log.warning("%s: nothing to show. %s", stream.title, decoder.error())
            self._close_decoder()
        return shown > 0


class Session:
    def __init__(
        self,
        connection: socket.socket,
        channels: ChannelFile,
        stations: Stations,
        catalogue: Catalogue,
        youtube: Callable[[], YouTube],
        plex: Callable[[], Plex],
        app: AppSettings | None,
    ):
        self._connection, self._channels, self._stations = connection, channels, stations
        self._app = AppLink(app, self._command, self._show_linked) if app else None
        self._phones, self._code = "", ""
        self._catalogue = catalogue
        self._pictures = ThreadPoolExecutor(max_workers=PICTURES_AT_ONCE)
        self._wanted: list[str] = []
        self._last_cast = LastCast()
        self._youtube, self._plex = youtube, plex
        self._sending = threading.Lock()
        self._broadcast: Broadcast | None = None
        self._generation = 0

    def run(self) -> None:
        try:
            lines = self._lines()
            if next(lines, None) != HELLO.decode():
                return
            if self._app:
                self._app.start()
            for line in lines:
                self._obey(line)
        except OSError as reason:
            log.info("connection lost: %s", reason)
        finally:
            self._stop()
            if self._app:
                self._app.stop()
            self._pictures.shutdown(wait=False, cancel_futures=True)
            self._connection.close()

    def _lines(self):
        with self._connection.makefile("rb") as commands:
            while (line := commands.readline(MAX_LINE)).endswith(b"\n"):
                yield line.decode(errors="replace").strip()

    def _obey(self, line: str) -> None:
        command, _, rest = line.partition(" ")
        if command == "list":
            self._send_channels()
        elif command == "tune":
            generation, _, url = rest.partition(" ")
            self._tune(int(generation), url)
        elif command == "cast":
            generation, seconds, video, url = rest.split(" ", 3)
            self._start_cast(int(generation), float(seconds), video, url)
        elif command == "videos":
            threading.Thread(target=self._list_videos, args=(rest,), daemon=True).start()
        elif command == "pictures":
            self._wanted = rest.split()
            for video in self._wanted:
                self._pictures.submit(self._send_picture, video)
        elif command == "casting" and self._app:
            state, position, duration, volume, *video = rest.split()
            self._app.receiver.show(
                Playing(state, float(position), float(duration), int(volume), "".join(video).removeprefix(WATCH))
            )
        elif command == "refused" and self._app:
            self._app.receiver.refused()
        elif command == "code":
            threading.Thread(target=self._send_code, daemon=True).start()
        elif command == "stop":
            self._stop()
            self._generation = int(rest)
        elif command == "next":
            if self._broadcast and int(rest) == self._generation:
                self._broadcast.skip()
        elif command == "add":
            threading.Thread(target=self._add, args=(rest,), daemon=True).start()
        elif command == "remove":
            self._channels.remove(rest)
            self._send_channels()

    def _tune(self, generation: int, url: str) -> None:
        self._stop()
        self._generation = generation
        channel = self._channels.find(url)
        if not channel:
            return self._status(generation, "That channel is not on the list any more")
        self._start(generation, channel)

    def _start_cast(self, generation: int, seconds: float, video: str, url: str) -> None:
        self._stop()
        self._generation = generation
        is_guest = url == video
        channel = Channel("YouTube", Source("video", url)) if is_guest else self._channels.find(url)
        item = self._catalogue.item(video)
        if not channel or not item:
            return self._send(ENDED, generation, b"it is not on the list any more")
        self._start(generation, channel, Cast(item, seconds, self._last_cast, lambda: self._goes_on_after(video), is_guest))

    def _goes_on_after(self, video: str) -> bool:
        return bool(self._app) and self._app.receiver.goes_on_after(video.removeprefix(WATCH))

    def _command(self, *words: str | int) -> None:
        """From YouTube's app to the TV."""
        if words[0] == "play":
            self._catalogue.let_in(guest(words[1]))
        self._try_to_send(COMMAND, "\t".join(map(str, words)).encode())

    def _show_linked(self, phones: list[str]) -> None:
        self._phones = plain(", ".join(phones))
        self._send_link()

    def _send_code(self) -> None:
        try:
            self._code = self._app.code() if self._app else "!The link to YouTube's app is switched off"
        except (NoAnswer, OSError) as reason:
            log.info("no code for YouTube's app: %s", reason)
            self._code = f"!{plain(str(reason))}"
        self._send_link()

    def _send_link(self) -> None:
        self._try_to_send(LINK, f"{self._phones}\n{self._code}".encode())

    def _start(self, generation: int, channel: Channel, cast: Cast | None = None) -> None:
        self._broadcast = Broadcast(
            channel,
            self._stations,
            self._catalogue,
            self._youtube(),
            self._plex(),
            lambda kind, *parts: self._send(kind, generation, *parts),
            lambda text: self._status(generation, text),
            cast,
        )
        self._broadcast.start()

    def _stop(self) -> None:
        broadcast, self._broadcast = self._broadcast, None
        if broadcast:
            broadcast.stop()

    def _add(self, text: str) -> None:
        try:
            source = parse_source(text)
            self._status(0, f"Looking for {text}...")
            name = (self._plex() if source.kind == "plex" else self._youtube()).name(source)
            self._channels.add(name, source)
            self._status(0, f"Added {name}" if source.kind == "plex" else f"Added {name} to the phone")
            self._send_channels()
        except (BadAddress, LookupFailed) as reason:
            log.info("add %r: %s", text, reason)
            self._status(0, f"Could not add {text}: {reason}")
        except OSError as reason:
            log.info("add %r: %s", text, reason)

    def _list_videos(self, url: str) -> None:
        channel = self._channels.find(url)
        try:
            items = self._catalogue.programmes(channel, self._youtube(), self._plex()) if channel else []
            lines = [f"{item.url}\t{item.duration:.0f}\t{plain(item.title)}" for item in items] or ["!it has no videos"]
        except LookupFailed as reason:
            log.info("videos of %s: %s", url, reason)
            lines = [f"!{plain(str(reason))}"]
        self._try_to_send(VIDEOS, "\n".join([url, *lines]).encode())

    def _send_picture(self, video: str) -> None:
        if video not in self._wanted:
            return
        try:
            picture = self._catalogue.picture(video, self._youtube())
        except LookupFailed as reason:
            log.info("picture of %s: %s", video, reason)
            picture = b""
        self._try_to_send(PICTURE, video.encode() + b"\n", picture)

    def _try_to_send(self, kind: bytes, *parts: bytes) -> None:
        try:
            self._send(kind, 0, *parts)
        except OSError as reason:
            log.info("connection lost: %s", reason)

    def _send_channels(self) -> None:
        listing = "\n".join(f"{c.source.url}\t{plain(c.name)}" for c in self._channels.load())
        self._send(LIST, 0, listing.encode())

    def _status(self, generation: int, text: str) -> None:
        self._send(STATUS, generation, plain(text)[:200].encode())

    def _send(self, kind: bytes, generation: int, *parts: bytes) -> None:
        with self._sending:
            self._connection.sendall(HEADER.pack(kind, generation, sum(map(len, parts))))
            for part in parts:
                self._connection.sendall(part)


def serve(
    listener: socket.socket,
    channels: ChannelFile,
    youtube: Callable[[], YouTube],
    plex: Callable[[], Plex],
    app: AppSettings | None = None,
) -> None:
    stations, catalogue = Stations(), Catalogue()
    while True:
        try:
            connection, _ = listener.accept()
        except OSError:
            return
        connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        session = Session(connection, channels, stations, catalogue, youtube, plex, app)
        threading.Thread(target=session.run, daemon=True).start()


def main() -> None:
    parser = argparse.ArgumentParser(prog="larp-tv", description="Feeds YouTube and Plex channels to the TVs in the game.")
    parser.add_argument("--port", type=int, default=PORT)
    parser.add_argument("--channels", type=Path, default=Path.home() / ".config/larp-tv/channels.txt")
    parser.add_argument("--tv-name", default="Vice City TV", help="what YouTube's own app calls the TV")
    parser.add_argument("--cast-icon", type=int, default=0, metavar="PORT", help="show the TV behind the app's cast icon too")
    parser.add_argument("--no-app", action="store_true", help="don't let YouTube's own app link to the TV")
    parser.add_argument(
        "--verbose", action="store_true", help="also log what YouTube's app and the TV say to each other, by name"
    )
    options = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    log.setLevel(logging.DEBUG if options.verbose else logging.INFO)
    channels = ChannelFile(options.channels)
    log.info("%d channels in %s, port %d", len(channels.load()), options.channels, options.port)
    settings = options.channels.with_name("plex.txt")
    app = None if options.no_app else AppSettings(options.channels.with_name("screen.json"), options.tv_name, options.cast_icon)
    serve(socket.create_server(("127.0.0.1", options.port)), channels, YouTube, lambda: Plex(settings), app)
