import threading
import time

import pytest
from conftest import answer

from larp_tv.channels import parse_source
from larp_tv.decoder import ffmpeg_command
from larp_tv.stream import Cancelled, Input, LookupFailed, Stream
from larp_tv.youtube import read_items, read_stream

BASE = "https://www.youtube.com/@xyz"


def test_live_only_when_live(youtube):
    source = parse_source(BASE)
    assert youtube({f"{BASE}/live": answer("u", "On air", live=True)})().live(source).title == "On air"
    assert youtube({f"{BASE}/live": answer("u", "Old stream")})().live(source) is None
    assert youtube({})().live(source) is None


def test_falls_back_to_past_streams(youtube):
    entries = {"entries": [{"id": "1", "title": "One", "duration": 9}]}
    assert [i.title for i in youtube({f"{BASE}/streams": entries})().items(parse_source(BASE))] == ["One"]


def test_what_is_live_comes_first(youtube):
    streams = [{"id": "live", "live_status": "is_live"}, {"id": "past", "live_status": "was_live", "duration": 9}]
    answers = {f"{BASE}/streams": {"entries": streams}, f"{BASE}/videos": {"entries": [{"id": "video", "duration": 9}]}}
    items = youtube(answers)().items(parse_source(BASE))
    assert [(item.url.rpartition("=")[2], item.is_live) for item in items] == [("live", True), ("video", False)]


def test_a_channel_of_one_video(youtube):
    url = "https://www.youtube.com/watch?v=aaaaaaaaaaa"
    items = youtube({url: {"id": "aaaaaaaaaaa", "title": "One", "duration": 9}})().items(parse_source(url))
    assert [(item.url, item.title) for item in items] == [(url, "One")]


def test_upcoming_videos_are_left_out():
    assert read_items({"entries": [None, {"id": "1", "title": "Soon", "duration": None}]}) == []


def test_videos_for_members_only_are_left_out():
    entries = [{"id": "1", "duration": 9, "availability": "subscriber_only"}, {"id": "2", "duration": 9, "availability": None}]
    assert [item.url[-1] for item in read_items({"entries": entries})] == ["2"]


def test_error_text_reaches_the_viewer(youtube):
    with pytest.raises(LookupFailed, match="not found"):
        youtube({})().stream("https://www.youtube.com/watch?v=1")


def test_cancel_ends_a_running_lookup(youtube):
    lookup = youtube({"slow": "hang"})()
    threading.Timer(0.5, lookup.cancel).start()
    began = time.monotonic()
    with pytest.raises(Cancelled):
        lookup.stream("slow")
    assert time.monotonic() - began < 5


def test_separate_live_halves_are_lined_up():
    picture, sound = Input("http://v", "agent", True), Input("http://a", "agent", True)
    command = ffmpeg_command(Stream("t", True, picture, sound), 0, 3, 4)
    assert command[command.index("-isync") + 1] == "0"
    assert command.index("http://v") < command.index("-isync") < command.index("http://a")
    assert "1:a:0" in command
    assert "-isync" not in ffmpeg_command(Stream("t", False, picture, sound), 9, 3, 4)


def test_picks_the_halves_from_yt_dlp():
    halves = [
        {"url": "a", "vcodec": "none", "acodec": "opus"},
        {"url": "v", "vcodec": "avc1", "acodec": "none", "protocol": "m3u8_native"},
    ]
    stream = read_stream({"title": "t", "requested_formats": halves})
    assert (stream.video.url, stream.video.playlist, stream.audio.url) == ("v", True, "a")
