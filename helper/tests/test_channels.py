import pytest

from larp_tv.channels import BadAddress, ChannelFile, Source, parse_source

LOFI = Source("channel", "https://www.youtube.com/@LofiGirl")


@pytest.mark.parametrize(
    "text, expected",
    [
        ("@LofiGirl", LOFI),
        (" LofiGirl ", LOFI),
        ("https://www.youtube.com/@LofiGirl/streams", LOFI),
        ("youtube.com/@LofiGirl?si=x", LOFI),
        ("https://youtube.com/channel/UC-_x", Source("channel", "https://www.youtube.com/channel/UC-_x")),
        ("https://www.youtube.com/playlist?list=PL_1-a", Source("playlist", "https://www.youtube.com/playlist?list=PL_1-a")),
        ("https://youtu.be/aqz-KE-bpKQ?t=4", Source("video", "https://www.youtube.com/watch?v=aqz-KE-bpKQ")),
        ("https://www.youtube.com/watch?v=aqz-KE-bpKQ&list=PL1", Source("video", "https://www.youtube.com/watch?v=aqz-KE-bpKQ")),
        ("plex show: Red Show,  Blue", Source("plex", "plex show: Red Show, Blue")),
        ("Plex Shows:Red Show", Source("plex", "plex show: Red Show")),
        ("plex movie: Comedy", Source("plex", "plex movies: Comedy")),
        ("PLEX MOVIES", Source("plex", "plex movies")),
        ("plex", Source("channel", "https://www.youtube.com/@plex")),
        ("https://www.youtube.com/live/aqz-KE-bpKQ", Source("video", "https://www.youtube.com/watch?v=aqz-KE-bpKQ")),
    ],
)
def test_reads_addresses(text, expected):
    assert parse_source(text) == expected


@pytest.mark.parametrize(
    "text",
    ["", "--exec=x", "https://example.com/@LofiGirl", "file:///etc/passwd", "https://www.youtube.com/", "https://youtu.be/short"],
)
def test_refuses_everything_else(text):
    with pytest.raises(BadAddress):
        parse_source(text)


def test_starts_with_channels_and_keeps_hand_edits(tmp_path):
    file = ChannelFile(tmp_path / "new" / "channels.txt")
    assert [c.name for c in file.load()] == ["Lofi Girl", "NASA"]
    file.path.write_text("# mine\n@First\nrubbish line here\nSecond = https://www.youtube.com/@second")
    file.add("Third = one", parse_source("@third"))
    file.add("Again", parse_source("@third"))
    assert [c.name for c in file.load()] == ["@First", "Second", "Third one"]
    file.remove("https://www.youtube.com/@second")
    assert file.path.read_text() == "# mine\n@First\nrubbish line here\nThird one = https://www.youtube.com/@third\n"


def test_a_plex_channel_without_a_name_is_called_what_it_plays(tmp_path):
    file = ChannelFile(tmp_path / "channels.txt")
    file.path.write_text("plex show: Red Show\nMovie Night = plex movies: Comedy\nplex movies\n")
    assert [c.name for c in file.load()] == ["Red Show", "Movie Night", "Movies"]
