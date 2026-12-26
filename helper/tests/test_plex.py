import os
import time

import pytest
from conftest import TOKEN

from larp_tv.channels import parse_source
from larp_tv.decoder import SILENCE, Decoder, input_list
from larp_tv.plex import Plex, _item
from larp_tv.stream import Cancelled, LookupFailed


def titles(plex, text):
    return sorted(item.title for item in plex.items(parse_source(text)))


def test_a_show_gives_its_episodes(plex):
    items = plex().items(parse_source("plex show: Red Show"))
    assert [(i.title, i.duration) for i in items] == [("Red Show S01E01 Rouge", 60), ("Red Show S01E02 Crimson", 60)]


def test_names_are_forgiving_about_case_and_punctuation(plex):
    assert len(titles(plex(), "plex shows: red-show!")) == 2


def test_shows_are_mixed_and_a_title_may_hold_commas(plex):
    assert len(titles(plex(), "plex show: Red Show, Blue, Green and Co")) == 3


@pytest.mark.parametrize("name", ["Films", "Comedy", "Best of"])
def test_movies_come_from_a_library_a_genre_or_a_collection(plex, name):
    assert "Red Film (1999)" in titles(plex(), f"plex movies: {name}")


def test_a_genre_without_well_rated_films_plays_what_it_has(plex):
    assert titles(plex(), "plex movies: Home Video") == ["Blue Film", "Green Film"]


def test_a_genre_plays_only_films_that_critics_and_viewers_like(plex):
    assert titles(plex(), "plex movies: Comedy") == ["Red Film (1999)"]


def test_no_name_means_everything(plex):
    assert len(titles(plex(), "plex movies")) == 3


def test_a_collection_of_shows_gives_episodes(plex):
    assert len(titles(plex(), "plex show: Colours")) == 2


def test_an_unknown_name_says_what_is_close(plex):
    with pytest.raises(LookupFailed, match='no show called "Red Shaw". Did you mean Red Show?'):
        plex().items(parse_source("plex show: Red Shaw"))


def test_an_ordinary_film_is_played_as_it_is_in_the_chosen_language(plex):
    stream = plex().stream("/library/metadata/201", 30)
    assert stream.video.url.endswith("/library/parts/201/file.mkv")
    assert stream.audio is stream.video
    assert stream.audio_track == 1
    assert TOKEN in stream.video.secret_header
    assert TOKEN not in stream.video.url


@pytest.mark.parametrize("film", ["202", "203"])  # 4K with HDR, and one with subtitles switched on
def test_plex_converts_what_the_tv_can_not_show(plex, film):
    server = plex()
    stream = server.stream(f"/library/metadata/{film}", 30)
    assert "/transcode/universal/start?" in stream.video.url
    assert "protocol=http" in stream.video.url  # ffmpeg reads a playlist from its first piece, however late it starts
    assert "offset=30" in stream.video.url
    assert "inpoint" not in input_list(stream.video, 30)  # Plex begins there
    assert stream.audio_track == 0
    assert bool(stream.audio) == (film == "202")  # the other is a silent film
    assert TOKEN not in stream.video.url
    assert plex.asked[-1].startswith("/video/:/transcode/universal/decision")  # it refuses to start without
    stream.finished()
    assert plex.asked[-1].startswith("/video/:/transcode/universal/stop")


def test_a_wrong_token_is_said_without_showing_it(plex):
    with pytest.raises(LookupFailed, match="refused the token") as failure:
        plex(token="wrong").items(parse_source("plex movies"))
    assert "wrong" not in str(failure.value)


def test_a_server_that_is_away(tmp_path):
    settings = tmp_path / "plex.txt"
    settings.write_text(f"address = http://127.0.0.1:9\ntoken = {TOKEN}\n")
    with pytest.raises(LookupFailed, match="did not answer"):
        Plex(settings).items(parse_source("plex movies"))


def test_no_settings(tmp_path):
    with pytest.raises(LookupFailed, match="plex.txt"):
        Plex(tmp_path / "plex.txt").items(parse_source("plex movies"))


def test_cancelled(plex):
    server = plex()
    server.cancel()
    with pytest.raises(Cancelled):
        server.items(parse_source("plex movies"))


def test_the_token_stays_out_of_the_process_list(plex, clips, monkeypatch):
    import larp_tv.decoder as decoder

    commands = []
    start = decoder.subprocess.Popen
    monkeypatch.setattr(decoder.subprocess, "Popen", lambda command, **more: commands.append(command) or start(command, **more))
    playing = decoder.Decoder(plex().stream("/library/metadata/201", 0))
    assert next(playing.ticks())
    playing.close()
    assert TOKEN not in " ".join(commands[0])
    assert not any(TOKEN in value for value in os.environ.values())


def test_evening_out_the_loudness_does_not_hold_up_the_picture(plex):
    playing = Decoder(plex().stream("/library/metadata/202", 0))
    ticks = playing.ticks()
    next(ticks)
    began = time.monotonic()
    sounds = [next(ticks)[0] for _ in range(60)]
    waited = time.monotonic() - began
    playing.close()
    assert waited < 10  # it takes minutes when picture and sound wait for each other
    assert SILENCE not in sounds[15:]


def test_a_file_name_is_no_title():
    entry = {"ratingKey": "1", "grandparentTitle": "House", "parentIndex": 1, "index": 15}
    assert _item({**entry, "title": "House.S01E15.1080p.BluRay.x265-RARBG"}).title == "House S01E15"
    assert _item({**entry, "title": "Mob Rules"}).title == "House S01E15 Mob Rules"


def test_a_film_shows_its_wide_picture_and_an_episode_its_scene():
    entry = {"ratingKey": "1", "title": "X", "art": "/art", "thumb": "/thumb"}
    assert _item({**entry, "type": "movie"}).picture == "/art"
    assert _item({**entry, "type": "episode"}).picture == "/thumb"
    assert _item({"ratingKey": "1", "title": "X"}).picture == ""
