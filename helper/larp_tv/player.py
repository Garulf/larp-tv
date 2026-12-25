"""The player YouTube shows for a moment when a video starts: title, progress bar and buttons. Only to look at.

It is written as ASS subtitles, which ffmpeg draws into the picture in step with the video.
"""

import functools
import math
import subprocess
from dataclasses import dataclass

SHOWN_SECONDS = 4.5
FADE_IN_MS, FADE_OUT_MS = 150, 400
MOST_LETTERS = 54
LEFT, RIGHT = 40, 1240
BAR_TOP, BAR_BOTTOM = 604, 612
BUTTONS = 662  # the height of their middle
WHITE, GREY, RED, BLACK = "FFFFFF", "D0D0D0", "3300FF", "000000"  # blue, green, red
AVATARS = ("4B51F4", "B0407B", "9A6000", "5A8A00", "0070EF", "7A5C45")

HEADER = """\
[Script Info]
ScriptType: v4.00+
PlayResX: 1280
PlayResY: 720
WrapStyle: 2
YCbCr Matrix: None

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, OutlineColour, BackColour, Bold, BorderStyle, Outline, Shadow, Alignment
Style: Player,Roboto,32,&H00FFFFFF,&H00000000,&H00000000,0,1,0,0,7

[Events]
Format: Layer, Start, End, Style, Text
"""


@dataclass(frozen=True)
class Showing:
    title: str
    channel: str
    live: bool
    position: float = 0
    duration: float = 0


@functools.cache
def can_draw() -> bool:
    """False when ffmpeg was built without subtitles. The video then plays without a player."""
    listed = subprocess.run(["ffmpeg", "-hide_banner", "-filters"], capture_output=True, text=True, check=False).stdout
    return any(line.split()[1:2] == ["ass"] for line in listed.splitlines())


def script(showing: Showing) -> str:
    lines = [_event(text, 0, SHOWN_SECONDS) for text in _still(showing)]
    lines += [_event(text, start, end) for start, end in _seconds(showing.position) for text in _moving(showing, start)]
    return HEADER + "\n".join([*lines, *_play_flash()]) + "\n"


def clock(seconds: float) -> str:
    minutes, rest = divmod(int(seconds), 60)
    hours, minutes = divmod(minutes, 60)
    return f"{hours}:{minutes:02}:{rest:02}" if hours else f"{minutes}:{rest:02}"


def _seconds(position: float) -> list[tuple[float, float]]:
    """The time the player shows, cut where its clock goes on."""
    first = 1 - position % 1
    cuts = [0.0, *(first + n for n in range(int(SHOWN_SECONDS) + 1) if first + n < SHOWN_SECONDS), SHOWN_SECONDS]
    return list(zip(cuts, cuts[1:]))


def _still(showing: Showing) -> list[str]:
    name = _words(showing.channel)
    avatar = AVATARS[sum(map(ord, name)) % len(AVATARS)]
    return [
        _shape(_box(-120, -120, 1400, 70), 0, 0, BLACK, alpha=70, blur=40),
        _shape(_box(-120, 0, 1400, 220), 0, 620, BLACK, alpha=50, blur=40),
        _shape(_circle(32), LEFT + 32, 62, avatar),
        _text(name[:1].upper(), LEFT + 32, 62, 36, middle="centre"),
        _text(_words(showing.title), LEFT + 82, 44, 36),
        _text(name, LEFT + 82, 82, 26, GREY),
        _shape(_box(0, 0, RIGHT - LEFT, BAR_BOTTOM - BAR_TOP), LEFT, BAR_TOP, WHITE, alpha=170),
        _shape(_box(0, -17, 11, 17) + _box(21, -17, 32, 17), LEFT + 4, BUTTONS, WHITE),  # pause
        _shape("m 0 -16 l 24 0 0 16 " + _box(26, -16, 31, 16), LEFT + 74, BUTTONS, WHITE),  # next
        _shape("m 0 -7 l 8 -7 19 -17 19 17 8 7 0 7 ", LEFT + 142, BUTTONS, WHITE),  # sound
        _shape(_arc(9, 4) + _arc(17, 4), LEFT + 164, BUTTONS, WHITE),
        _shape(_gear(), RIGHT - 84, BUTTONS, WHITE),
        _shape(_corners(20, 15, 11, 4), RIGHT - 22, BUTTONS, WHITE),  # full screen
    ]


def _moving(showing: Showing, second: float) -> list[str]:
    now = showing.position + second
    part = 1.0 if showing.live or not showing.duration else min(1.0, now / showing.duration)
    done = round((RIGHT - LEFT) * part)
    time = f"{clock(now + 0.01)} / {clock(showing.duration)}"
    label = [_shape(_circle(7), LEFT + 214, BUTTONS, RED), _text("LIVE", LEFT + 230, BUTTONS, 28)] if showing.live else []
    if not showing.live and showing.duration:
        label = [_text(time, LEFT + 208, BUTTONS, 28)]
    return [
        _shape(_box(0, 0, max(done, 1), BAR_BOTTOM - BAR_TOP), LEFT, BAR_TOP, RED),
        _shape(_circle(11), LEFT + done, (BAR_TOP + BAR_BOTTOM) // 2, RED),
        *label,
    ]


def _play_flash() -> list[str]:
    """The round sign in the middle that grows and goes when a video starts to play."""
    grows = r"{\fscx80\fscy80\t(0,600,\fscx130\fscy130)\fad(0,450)}"
    return [
        _line(grows + _shape(_circle(52), 640, 360, BLACK, alpha=110), 0, 0.6, layer=1),
        _line(grows + _shape("m -16 -24 l 26 0 -16 24", 640, 360, WHITE), 0, 0.6, layer=2),
    ]


def _event(text: str, start: float, end: float) -> str:
    fade = (FADE_IN_MS if start == 0 else 0, FADE_OUT_MS if end == SHOWN_SECONDS else 0)
    return _line(rf"{{\fad({fade[0]},{fade[1]})}}{text}", start, end)


def _line(text: str, start: float, end: float, layer: int = 0) -> str:
    return f"Dialogue: {layer},0:00:{start:05.2f},0:00:{end:05.2f},Player,{text}"


def _text(words: str, x: int, y: int, size: int, color: str = WHITE, middle: str = "left") -> str:
    return rf"{{\an{5 if middle == 'centre' else 4}\pos({x},{y})\fs{size}\1c&H{color}&}}{words}"


def _shape(path: str, x: int, y: int, color: str, alpha: int = 0, blur: int = 0) -> str:
    return rf"{{\an7\pos({x},{y})\1c&H{color}&\1a&H{alpha:02X}&\blur{blur}\p1}}{path}{{\p0}}"


def _words(text: str) -> str:
    """Text that ASS takes for nothing but text, cut to fit the screen."""
    text = " ".join(text.replace("\\", "/").replace("{", "(").replace("}", ")").split())
    return text if len(text) <= MOST_LETTERS else text[: MOST_LETTERS - 1].rstrip() + "…"


def _path(points: list[tuple[float, float]]) -> str:
    (x, y), *others = points
    return f"m {x:.0f} {y:.0f} l " + " ".join(f"{x:.0f} {y:.0f}" for x, y in others) + " "


def _box(left: int, top: int, right: int, bottom: int) -> str:
    return _path([(left, top), (right, top), (right, bottom), (left, bottom)])


def _around(radius: float, turn: float) -> tuple[float, float]:
    return radius * math.cos(turn * math.tau), radius * math.sin(turn * math.tau)


def _circle(radius: float) -> str:
    return _path([_around(radius, step / 48) for step in range(48)])


def _arc(radius: float, stroke: float) -> str:
    turns = [(step - 6) / 40 for step in range(13)]
    return _path([_around(radius + stroke / 2, t) for t in turns] + [_around(radius - stroke / 2, t) for t in reversed(turns)])


def _gear() -> str:
    teeth = [_around(19 if step % 4 < 2 else 14, (step + 0.5) / 32) for step in range(32)]
    hole = [_around(6, -step / 24) for step in range(24)]  # the other way round, so that it stays open
    return _path(teeth) + _path(hole)


def _corners(right: int, bottom: int, length: int, stroke: int) -> str:
    corner = [(0, 0), (length, 0), (length, stroke), (stroke, stroke), (stroke, length), (0, length)]
    placed = [
        [(sideways * (x - right), upright * (y - bottom)) for x, y in corner] for sideways in (1, -1) for upright in (1, -1)
    ]
    return "".join(_path(points) for points in placed)
