import re

import pytest

from larp_tv.decoder import Decoder
from larp_tv.player import SHOWN_SECONDS, Showing, clock, script
from larp_tv.youtube import Input, Stream

VIDEO = Showing("A title", "A channel", live=False, position=59.4, duration=3700)


def spoken(showing):
    """What the player says, without ASS's commands and shapes."""
    lines = [re.sub(r"\\p1}.*?{\\p0}", "}", line) for line in script(showing).splitlines() if line.startswith("Dialogue")]
    return [words for line in lines if (words := re.sub(r"{.*?}", "", line.split(",", 4)[4]))]


def is_red_at_the_bar(picture, x=100):
    red, green, blue = picture[(608 * 1280 + x) * 4 :][:3]
    return red > 200 and green < 60 and blue < 100


@pytest.fixture
def green(clips):
    source = Input(clips["long"], "", False)
    return Stream("Green", False, source, None, 6)


def test_clock():
    assert [clock(s) for s in (0, 59.9, 61, 3725)] == ["0:00", "0:59", "1:01", "1:02:05"]


def test_the_clock_goes_on_while_the_player_shows():
    times = [words for words in spoken(VIDEO) if "/" in words]
    assert times == [f"{now} / 1:01:40" for now in ("0:59", "1:00", "1:01", "1:02", "1:03")]


def test_a_live_stream_has_no_clock():
    said = spoken(Showing("A title", "A channel", live=True))
    assert "LIVE" in said and not any("/" in words for words in said)


def test_a_title_cannot_give_commands():
    said = spoken(Showing(r"{\fs900}Big\N title " + "x" * 80, "{", live=False))
    assert said[1].startswith("(/fs900)Big/N title xxx") and said[1].endswith("…")


def test_the_player_shows_first_and_then_goes(green):
    decoder = Decoder(green, 0, Showing("Green", "X", live=False, position=3, duration=6))
    bar = [(is_red_at_the_bar(picture), is_red_at_the_bar(picture, x=1100)) for _, picture in decoder.ticks()]
    decoder.close()
    assert len(bar) == 180  # also without any sound to wait for
    assert bar[30] == (True, False)
    assert not any(played for played, _ in bar[int(SHOWN_SECONDS * 30) + 1 :])


def test_the_video_plays_when_ffmpeg_cannot_draw(green, monkeypatch):
    monkeypatch.setattr("larp_tv.player.can_draw", lambda: False)
    decoder = Decoder(green, 0, VIDEO)
    _, picture = next(decoder.ticks())
    decoder.close()
    assert not is_red_at_the_bar(picture)
