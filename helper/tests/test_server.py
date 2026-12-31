import socket
import threading
import time
from unittest.mock import patch

import pytest
from conftest import answer
from fake_youtube import Lounges

from larp_tv.app_link import AppSettings
from larp_tv.catalogue import PICTURE_BYTES as PREVIEW_BYTES
from larp_tv.channels import ChannelFile
from larp_tv.decoder import PICTURE_BYTES, SILENCE, SOUND_BYTES
from larp_tv.server import COMMAND, ENDED, HEADER, LINK, LIST, PICTURE, STATUS, TICK, VIDEOS, plain, serve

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

    def start(answers, channels="X = @xyz\n", app=None):
        path = tmp_path / "channels.txt"
        path.write_text(channels)
        listener = socket.create_server(("127.0.0.1", 0))
        listeners.append(listener)
        threading.Thread(target=serve, args=(listener, ChannelFile(path), youtube(answers), plex, app), daemon=True).start()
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
    viewer.say("stop 2")
    deadline = time.time() + 5
    # Like the plugin, drain any frame already in flight so sendall can return and release the Plex session.
    viewer.say("list")
    viewer.hear(LIST)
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


@pytest.fixture
def caster(station, clips):
    """A viewer whose phone has seen the videos of X: long, of six seconds, and the refused one."""
    answers = {f"{BASE}/videos": uploads("long", "refused")}
    answers[f"{WATCH}long"] = [answer(clips["long"], "Long", sound=False), None]
    answers[f"{WATCH}refused"] = answer("/nowhere.mkv", "Refused")
    viewer = Viewer(station(answers))
    viewer.say(f"videos {BASE}")
    assert viewer.hear(VIDEOS).decode().splitlines() == [BASE, f"{WATCH}long\t1\tLong", f"{WATCH}refused\t1\tRefused"]
    return viewer


def ticks_until_the_end(viewer, generation):
    ticks = 0
    while True:
        kind, heard, length = HEADER.unpack(viewer.stream.read(HEADER.size))
        content = viewer.stream.read(length)
        ticks += kind == TICK and heard == generation
        if kind == ENDED and heard == generation:
            return ticks, content


def test_a_cast_plays_one_video_to_its_end(caster):
    caster.say(f"cast 3 0 {WATCH}long {BASE}")
    assert color(caster.hear(TICK, 3)) == GREEN
    ticks, reason = ticks_until_the_end(caster, 3)
    assert 170 <= ticks + 1 <= 185 and reason == b""


def test_a_cast_goes_on_after_a_pause_without_asking_youtube_again(caster):
    caster.say(f"cast 1 0 {WATCH}long {BASE}")
    caster.hear(TICK, 1)
    caster.say("stop 2")
    caster.say(f"cast 3 4.5 {WATCH}long {BASE}")  # the second time YouTube knows nothing of it
    ticks, reason = ticks_until_the_end(caster, 3)
    assert 40 <= ticks <= 50 and reason == b""


def test_a_cast_that_fails_says_why(caster):
    caster.say(f"cast 1 0 {WATCH}refused {BASE}")
    assert ticks_until_the_end(caster, 1) == (0, b"the video could not be played")
    caster.say(f"cast 2 0 {WATCH}gone {BASE}")
    assert ticks_until_the_end(caster, 2) == (0, b"it is not on the list any more")


def test_preview_pictures(station, clips):
    listed = uploads("red", "blue")
    viewer = Viewer(station({f"{BASE}/videos": listed}))
    viewer.say(f"videos {BASE}")
    viewer.hear(VIDEOS)
    with patch("larp_tv.youtube.urlopen", lambda url, timeout: open(clips[url.split("/")[4]], "rb")):
        viewer.say(f"pictures {WATCH}red {WATCH}blue {WATCH}gone")
        heard = dict(viewer.hear(PICTURE).split(b"\n", 1) for _ in range(3))
    assert len(heard[f"{WATCH}blue".encode()]) == PREVIEW_BYTES
    assert heard[f"{WATCH}blue".encode()][0] > 250
    assert heard[f"{WATCH}red".encode()][2] > 250
    assert heard[f"{WATCH}gone".encode()] == b""  # not on the list


def test_the_phone_is_told_why_a_channel_has_no_videos(station):
    viewer = Viewer(station({}))
    viewer.say(f"videos {BASE}")
    assert viewer.hear(VIDEOS).decode().splitlines() == [BASE, "!it has no videos"]


def test_a_queue_from_youtubes_app(station, clips, tmp_path):
    lounges, (red, blue) = Lounges(), ("redredredre", "blueblueblu")
    answers = {
        f"{WATCH}{red}": answer(clips["red"], "Red"),
        f"{WATCH}{blue}": {**answer(clips["blue"], "Blue"), "channel": "Someone"},
    }
    viewer = Viewer(station(answers, app=AppSettings(tmp_path / "screen.json", "TV", youtube=lounges.address)))
    viewer.say("code")
    assert viewer.hear(LINK) == b"\n123456789012"
    lounges.to_tv.put(["setPlaylist", {"videoId": red, "videoIds": f"{red},{blue}", "currentIndex": "0", "listId": "RQ"}])
    for generation, (video, seen, about) in enumerate(((red, RED, b"\tRed"), (blue, BLUE, b"Someone\tBlue")), 1):
        assert viewer.hear(COMMAND).decode().split("\t") == ["play", WATCH + video, "0"]
        viewer.say(f"cast {generation} 0 {WATCH}{video} {WATCH}{video}")
        viewer.say(f"casting playing 0.5 1 70 {WATCH}{video}")
        assert viewer.hear(COMMAND).endswith(about)
        assert color(viewer.hear(TICK, generation)) == seen
    assert viewer.hear(ENDED) == b""
    viewer.say("casting none 0 0 70")
    viewer.socket.close()
    lounges.to_tv.put(None)
    lounges.server.shutdown()
