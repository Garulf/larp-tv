import socket
import threading
import time

import pytest
from conftest import answer

from larp_tv.catalogue import PICTURE_BYTES as PREVIEW_BYTES
from larp_tv.channels import ChannelFile
from larp_tv.decoder import PICTURE_BYTES, SILENCE, SOUND_BYTES
from larp_tv.server import HEADER, LIST, PICTURE, STATUS, TICK, VIDEOS, plain, serve

BASE = "https://www.youtube.com/@xyz"


class Viewer:
    def __init__(self, address, hello=b"larp-tv 1\n"):
        self.socket = socket.create_connection(address, timeout=20)
        self.stream = self.socket.makefile("rb")
        self.socket.sendall(hello)

    def say(self, line):
        self.socket.sendall(line.encode() + b"\n")

    def hear(self, wanted, generation=None):
        while True:
            kind, heard, length = HEADER.unpack(self.stream.read(HEADER.size))
            content = self.stream.read(length)
            if kind == wanted and generation in (None, heard):
                return content


@pytest.fixture
def station(tmp_path, youtube, plex):
    listeners = []

    def start(answers, channels="X = @xyz\n"):
        path = tmp_path / "channels.txt"
        path.write_text(channels)
        listener = socket.create_server(("127.0.0.1", 0))
        listeners.append(listener)
        threading.Thread(target=serve, args=(listener, ChannelFile(path), youtube(answers), plex), daemon=True).start()
        return listener.getsockname()

    yield start
    for listener in listeners:
        listener.shutdown(socket.SHUT_RDWR)
        listener.close()


def color(tick):
    beside_the_middle = SOUND_BYTES + (360 * 1280 + 900) * 4
    return tuple(value > 128 for value in tick[beside_the_middle : beside_the_middle + 3])


RED, BLUE, GREEN = (True, False, False), (False, False, True), (False, True, False)


def test_a_live_channel_plays_picture_and_sound(station, clips):
    viewer = Viewer(station({f"{BASE}/live": answer(clips["red"], "On air", live=True)}))
    viewer.say("list")
    assert viewer.hear(LIST) == f"{BASE}\tX".encode()
    viewer.say(f"tune 1 {BASE}")
    ticks = [viewer.hear(TICK, 1) for _ in range(30)]
    assert {len(tick) for tick in ticks} == {SOUND_BYTES + PICTURE_BYTES}
    assert color(ticks[0]) == RED
    assert ticks[5][:SOUND_BYTES] != SILENCE
    assert ticks[0][SOUND_BYTES : SOUND_BYTES + 3] == b"\0\0\0"  # a 4:3 picture has black sides


def test_uploads_follow_each_other_and_can_be_skipped(station, clips):
    uploads = {"entries": [{"id": "red", "title": "Red", "duration": 1}, {"id": "blue", "title": "Blue", "duration": 1}]}
    watch = "https://www.youtube.com/watch?v="
    viewer = Viewer(
        station(
            {
                f"{BASE}/videos": uploads,
                f"{watch}red": answer(clips["red"], "Red"),
                f"{watch}blue": answer(clips["blue"], "Blue"),
            }
        )
    )
    viewer.say(f"tune 7 {BASE}")
    seen = [color(viewer.hear(TICK, 7))]
    while len(seen) < 3:
        now = color(viewer.hear(TICK, 7))
        if now != seen[-1]:
            seen.append(now)
    assert seen in ([RED, BLUE, RED], [BLUE, RED, BLUE])
    viewer.say("next 7")
    while color(viewer.hear(TICK, 7)) == seen[-1]:
        pass


def test_a_refused_address_is_looked_up_again(station, clips):
    watch = "https://www.youtube.com/watch?v="
    uploads = {"entries": [{"id": "red", "title": "Red", "duration": 60}, {"id": "blue", "title": "Blue", "duration": 60}]}
    answers = {
        f"{BASE}/videos": uploads,
        f"{watch}red": [answer("/gone.mkv", "Red"), answer(clips["red"], "Red")],
        f"{watch}blue": answer(clips["blue"], "Blue"),
    }
    viewer = Viewer(station(answers))
    viewer.say(f"tune 1 {BASE}")
    assert color(viewer.hear(TICK, 1)) == RED


def test_flipping_ends_the_old_channel(station, clips):
    other = "https://www.youtube.com/watch?v=aaaaaaaaaaa"
    answers = {f"{BASE}/live": answer(clips["red"], "On air", live=True), other: answer(clips["mute"], "Mute", sound=False)}
    viewer = Viewer(station(answers, f"X = @xyz\nY = {other}\n"))
    viewer.say(f"tune 1 {BASE}")
    viewer.hear(TICK, 1)
    viewer.say(f"tune 2 {other}")
    tick = viewer.hear(TICK, 2)
    assert color(tick) == GREEN
    assert tick[:SOUND_BYTES] == SILENCE


def test_add_and_remove(station):
    added = "https://www.youtube.com/@new"
    viewer = Viewer(station({added: {"channel": "New\tone", "title": "New - Videos"}}))
    viewer.say("add @new")
    assert viewer.hear(LIST) == f"{BASE}\tX\n{added}\tNew one".encode()
    viewer.say(f"remove {BASE}")
    assert viewer.hear(LIST) == f"{added}\tNew one".encode()
    viewer.say("add @gone")
    assert viewer.hear(STATUS).startswith(b"Looking")
    assert viewer.hear(STATUS).startswith(b"Could not add @gone")


def test_plays_when_linux_refuses_larger_pipes(station, clips, monkeypatch):
    def refuse(*_):
        raise PermissionError(1, "Operation not permitted")

    monkeypatch.setattr("larp_tv.decoder.fcntl.fcntl", refuse)
    viewer = Viewer(station({f"{BASE}/live": answer(clips["red"], "On air", live=True)}))
    viewer.say(f"tune 1 {BASE}")
    assert color(viewer.hear(TICK, 1)) == RED


def test_emoji_are_left_out():
    assert plain("lofi \U0001f384 radio\n\u2764\ufe0f café") == "lofi radio \u2764 café"


def test_a_channel_with_nothing_says_so(station):
    viewer = Viewer(station({}))
    viewer.say(f"tune 1 {BASE}")
    assert viewer.hear(STATUS) == b"Tuning in..."
    assert viewer.hear(STATUS).startswith(b"Off the air")


def test_strangers_are_hung_up_on(station):
    viewer = Viewer(station({}), b"POST / HTTP/1.1\nadd @evil\nlist\n")
    try:
        assert viewer.stream.read() == b""
    except ConnectionResetError:
        pass


def test_a_plex_channel_plays_its_films_and_can_be_skipped(station):
    viewer = Viewer(station({}, "Series = plex show: Red Show\n"))
    viewer.say("list")
    assert viewer.hear(LIST) == b"plex show: Red Show\tSeries"
    viewer.say("tune 1 plex show: Red Show")
    first = color(viewer.hear(TICK, 1))
    assert first in (RED, BLUE)
    viewer.say("next 1")
    while color(viewer.hear(TICK, 1)) == first:
        pass


def test_a_converted_film_is_ended_at_plex_when_the_viewer_leaves(station, plex):
    viewer = Viewer(station({}, "Films = plex movies: Best of\n"))
    viewer.say("tune 1 plex movies: Best of")
    while color(viewer.hear(TICK, 1)) != GREEN:
        viewer.say("next 1")
    viewer.say("stop 1")
    deadline = time.time() + 5
    while not any("/universal/stop" in asked for asked in plex.asked):
        assert time.time() < deadline
        time.sleep(0.05)


def test_adding_a_plex_channel(station):
    viewer = Viewer(station({}))
    viewer.say("add plex movies: Comedy")
    assert viewer.hear(LIST).endswith(b"\nplex movies: Comedy\tComedy")
    viewer.say("add plex movies: Tragedy")
    while not (said := viewer.hear(STATUS)).startswith(b"Could not add"):
        pass
    assert b'no movies called "Tragedy"' in said


def test_the_next_programme_is_ready_when_one_ends(station, plex):
    viewer = Viewer(station({}, "Short = plex show: Short Show\n"))
    plex.seconds_to_answer = 1.5
    viewer.say("tune 1 plex show: Short Show")
    ended = None
    while True:
        kind, _, length = HEADER.unpack(viewer.stream.read(HEADER.size))
        content = viewer.stream.read(length)
        if kind == STATUS and content.startswith(b"Next up"):
            ended = time.monotonic()
        elif kind == TICK and ended:
            break
        elif kind == TICK:
            time.sleep(1 / 30)
    assert time.monotonic() - ended < 1


WATCH = "https://www.youtube.com/watch?v="


def uploads(*names):
    return {"entries": [{"id": name, "title": name.title(), "duration": 1} for name in names]}


def test_a_chosen_video_plays_and_then_the_ones_after_it(station, clips):
    answers = {f"{BASE}/videos": uploads("red", "blue", "green"), f"{BASE}/live": answer(clips["long"], "On air", live=True)}
    answers |= {f"{WATCH}{name}": answer(clips[name], name.title()) for name in ("red", "blue", "green")}
    viewer = Viewer(station(answers))
    viewer.say(f"videos {BASE}")
    assert viewer.hear(VIDEOS).decode().splitlines() == [
        BASE,
        f"{WATCH}red\t1\tRed",
        f"{WATCH}blue\t1\tBlue",
        f"{WATCH}green\t1\tGreen",
    ]
    viewer.say(f"play 3 {WATCH}blue {BASE}")
    seen = []
    while len(seen) < 2:
        now = color(viewer.hear(TICK, 3))
        if now not in seen:
            seen.append(now)
    assert seen == [BLUE, GREEN]


def test_a_chosen_episode_plays_at_once(station):
    viewer = Viewer(station({}, "Colours = plex show: Red Show\n"))
    viewer.say("videos plex show: Red Show")
    listed = viewer.hear(VIDEOS).decode().splitlines()
    assert listed[1:] == [
        "/library/metadata/101\t60\tRed Show S01E01 Rouge",
        "/library/metadata/102\t60\tRed Show S01E02 Crimson",
    ]
    for generation, (key, wanted) in enumerate((("102", BLUE), ("101", RED)), 1):
        viewer.say(f"play {generation} /library/metadata/{key} plex show: Red Show")
        assert color(viewer.hear(TICK, generation)) == wanted


def test_preview_pictures(station):
    viewer = Viewer(station({}, "Colours = plex show: Red Show\n"))
    viewer.say("videos plex show: Red Show")
    viewer.hear(VIDEOS)
    viewer.say("pictures /library/metadata/101 /library/metadata/102 /library/metadata/999")
    heard = dict(viewer.hear(PICTURE).split(b"\n", 1) for _ in range(3))
    assert len(heard[b"/library/metadata/101"]) == PREVIEW_BYTES
    assert heard[b"/library/metadata/101"][0] > 250  # blue
    assert heard[b"/library/metadata/102"] == heard[b"/library/metadata/999"] == b""  # none in Plex, not on the list


def test_the_phone_is_told_why_a_channel_has_no_videos(station):
    viewer = Viewer(station({}, "Lost = plex show: Nothing Like It\n"))
    viewer.say("videos plex show: Nothing Like It")
    url, reason = viewer.hear(VIDEOS).decode().splitlines()
    assert url == "plex show: Nothing Like It" and reason.startswith("!Plex has no show called")
    viewer.say(f"play 5 {WATCH}gone plex show: Nothing Like It")
    assert viewer.hear(STATUS, 5) == b"That video is not on the list any more"
