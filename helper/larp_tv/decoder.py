"""Turns a stream into ticks: one picture and the sound that goes with it."""

import contextlib
import fcntl
import os
import queue
import re
import subprocess
import tempfile
import threading
from collections.abc import Iterator

from . import player
from .stream import Input, Stream

WIDTH, HEIGHT, FPS = 1280, 720, 30
SAMPLE_RATE = 48000
PICTURE_BYTES = WIDTH * HEIGHT * 4
SOUND_BYTES = SAMPLE_RATE // FPS * 4
SILENCE = bytes(SOUND_BYTES)
STALL_SECONDS = 20
LATE_SOUND_SECONDS = 2
PIPE_BYTES = 1 << 20
# In stereo first: what ffmpeg folds down after the filter becomes quiet again. The filter looks ahead for less than the
# pictures that can wait.
EVEN_LOUDNESS = "aformat=channel_layouts=stereo,dynaudnorm=f=100:g=9:p=0.9:m=30:r=0.16,alimiter=limit=0.8:level=0,"
PROTOCOLS = "pipe,http,https,tcp,tls,crypto"

FILTER = (
    f"fps={FPS}:start_time=0,scale={WIDTH}:{HEIGHT}:force_original_aspect_ratio=decrease,"
    f"pad={WIDTH}:{HEIGHT}:(ow-iw)/2:(oh-ih)/2,setsar=1"
)


class Stalled(Exception):
    pass


def ffmpeg_command(
    stream: Stream, start: float, picture_fd: int, sound_fd: int, player_fd: int | None = None, list_fd: int | None = None
) -> list[str]:
    command = ["ffmpeg", "-nostdin", "-v", "error", *_input(stream.video, start, list_fd)]
    sound_input = 0
    if stream.audio and stream.audio is not stream.video:
        # The two halves of a live stream can start segments apart: line them up by their timestamps.
        command += ["-isync", "0"] if stream.live else []
        command += _input(stream.audio, start)
        sound_input = 1
    drawn = "" if player_fd is None else f",ass=/dev/fd/{player_fd}"
    command += ["-map", "0:v:0", "-vf", f"{FILTER}{drawn},format=rgba", "-f", "rawvideo", f"pipe:{picture_fd}"]
    if stream.audio:
        command += ["-map", f"{sound_input}:a:{stream.audio_track}", "-ac", "2", "-ar", str(SAMPLE_RATE)]
        loudness = EVEN_LOUDNESS if stream.even_loudness else ""
        command += ["-af", f"{loudness}aresample=async=1000:first_pts=0", "-f", "s16le", f"pipe:{sound_fd}"]
    return command


def input_list(source: Input, start: float) -> str:
    """The input as ffmpeg's concat format, which can hold what must not be in the command line."""
    lines = ["ffconcat version 1.0", f"file '{source.url}'", f"option headers '{source.secret_header}'"]
    if start - source.begins_at >= 1:
        lines.append(f"inpoint {start - source.begins_at:.2f}")
    return "\n".join(lines) + "\n"


def _input(source: Input, start: float, list_fd: int | None = None) -> list[str]:
    if list_fd is not None:
        return ["-f", "concat", "-safe", "0", "-protocol_whitelist", PROTOCOLS, "-i", f"pipe:{list_fd}"]
    options = []
    if source.url.startswith("http"):
        options += ["-user_agent", source.user_agent]
        if not source.playlist:
            options += ["-reconnect", "1", "-reconnect_streamed", "1", "-reconnect_delay_max", "5"]
    if start > 0:
        options += ["-ss", f"{start:.2f}"]
    return [*options, "-i", source.url]


def _widen(pipe: int) -> None:
    """Fewer, larger reads. Linux refuses when the user's programs hold many pipes already, as a game does."""
    with contextlib.suppress(OSError):
        fcntl.fcntl(pipe, fcntl.F_SETPIPE_SZ, PIPE_BYTES)


def _filled_pipe(content: str) -> int:
    read, write = os.pipe()
    with open(write, "wb") as pipe:
        pipe.write(content.encode())
    return read


class Decoder:
    def __init__(self, stream: Stream, start: float = 0, showing: player.Showing | None = None):
        self._pictures: queue.Queue = queue.Queue(maxsize=FPS)
        self._sounds: queue.Queue = queue.Queue(maxsize=FPS * 20)
        self._closed = threading.Event()
        self._errors = tempfile.TemporaryFile()
        self._player = tempfile.TemporaryFile()
        player_fds = ()
        if showing and player.can_draw():
            self._player.write(player.script(showing).encode())
            self._player.flush()
            player_fds = (self._player.fileno(),)
        list_fd = _filled_pipe(input_list(stream.video, start)) if stream.video.secret_header else None
        picture_read, picture_write = os.pipe()
        sound_read, sound_write = os.pipe()
        for end in (picture_read, sound_read):
            _widen(end)
        try:
            self._process = subprocess.Popen(
                ffmpeg_command(stream, start, picture_write, sound_write, next(iter(player_fds), None), list_fd),
                pass_fds=(
                    picture_write,
                    *([sound_write] if stream.audio else []),
                    *player_fds,
                    *([] if list_fd is None else [list_fd]),
                ),
                stdout=subprocess.DEVNULL,
                stderr=self._errors,
            )
        except OSError:
            os.close(picture_read)
            os.close(sound_read)
            raise
        finally:
            self._player.close()
            if list_fd is not None:
                os.close(list_fd)
            os.close(picture_write)
            os.close(sound_write)
        self._readers = [
            threading.Thread(target=self._read, args=(picture_read, PICTURE_BYTES, self._pictures), daemon=True),
            threading.Thread(target=self._read, args=(sound_read, SOUND_BYTES, self._sounds), daemon=True),
        ]
        for reader in self._readers:
            reader.start()

    def ticks(self) -> Iterator[tuple[bytes, bytes]]:
        """(sound, picture) pairs until the stream ends or close() is called."""
        sound_ended = False
        owed = 0
        while not self._closed.is_set():
            try:
                picture = self._pictures.get(timeout=STALL_SECONDS)
            except queue.Empty:
                raise Stalled("the stream stopped sending") from None
            if picture is None:
                return
            sound = SILENCE
            while not sound_ended:
                try:
                    chunk = self._sounds.get(timeout=LATE_SOUND_SECONDS)
                except queue.Empty:
                    owed += 1
                    break
                if chunk is None:
                    sound_ended = True
                elif owed:
                    owed -= 1
                else:
                    sound = chunk
                    break
            yield sound, picture

    def error(self) -> str:
        if self._errors.closed:
            return ""
        self._errors.seek(0)
        text = self._errors.read().decode(errors="replace")
        return re.sub(r"https?://\S+|X-Plex-Token\W+\S+", "<address>", text).strip()[-500:]

    def close(self) -> None:
        self._closed.set()
        self._process.kill()
        self._process.wait()
        for reader, waiting in zip(self._readers, (self._pictures, self._sounds)):
            while reader.is_alive():
                try:
                    waiting.get(timeout=0.05)
                except queue.Empty:
                    pass
        self._errors.close()
        if self._pictures.empty():
            self._pictures.put(None)  # wakes ticks() if the loop above took the reader's own end mark

    @staticmethod
    def _read(descriptor: int, size: int, out: queue.Queue) -> None:
        with open(descriptor, "rb", buffering=0) as pipe:
            while True:
                block = bytearray(size)
                view, filled = memoryview(block), 0
                while filled < size and (count := pipe.readinto(view[filled:])):
                    filled += count
                if filled < size:
                    break
                out.put(block)
        out.put(None)
