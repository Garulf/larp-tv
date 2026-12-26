import json

import pytest

from larp_tv.receiver import WATCH, Playing, Receiver

ONE, TWO, THREE = "aaaaaaaaaaa", "bbbbbbbbbbb", "ccccccccccc"


class Desk:
    """A receiver with what it told the TV, the app and the player."""

    def __init__(self):
        self.told, self.said, self.linked = [], [], []
        self.receiver = Receiver(lambda *words: self.told.append(words), lambda *said: self.said.extend(said), self.linked.append)

    def hear(self, name, **content):
        self.receiver.hear(name, content)

    def show(self, state="playing", position=0.0, video=ONE, volume=70):
        self.receiver.show(Playing(state, position, 100 if video else 0, volume, video))

    def last(self, name):
        return next(content for said, content in reversed(self.said) if said == name)

    def names(self):
        names = [name for name, _ in self.said]
        self.said.clear()
        return names


@pytest.fixture
def desk():
    return Desk()


def cast(desk, video=ONE, queue=(ONE, TWO, THREE), at="0"):
    desk.hear(
        "setPlaylist", videoId=video, videoIds=",".join(queue), currentIndex=str(queue.index(video)), currentTime=at, listId="RQ"
    )


def test_a_video_from_the_app_plays_and_the_app_is_told(desk):
    cast(desk, TWO, at="12.5")
    assert desk.told == [("play", WATCH + TWO, 12)]
    assert desk.last("nowPlaying")["videoId"] == TWO and desk.last("nowPlaying")["state"] == 3
    desk.show("none", video="")  # from before
    desk.show("loading", video=TWO)
    desk.show("playing", 13, TWO)
    assert desk.last("onStateChange")["state"] == 1 and desk.last("onStateChange")["duration"] == 100
    assert desk.last("nowPlaying")["currentIndex"] == 1 and desk.last("nowPlaying")["listId"] == "RQ"
    assert desk.last("onHasPreviousNextChanged") == {"hasPrevious": True, "hasNext": True}


def test_the_app_is_only_told_what_it_can_not_know(desk):
    cast(desk)
    desk.show("playing", 0)
    desk.names()
    desk.show("playing", 1)
    assert desk.names() == []
    desk.show("playing", 40)
    assert desk.names() == ["onStateChange"]
    desk.show("paused", 40)
    assert desk.names() == ["nowPlaying", "onStateChange"]
    desk.show("paused", 40, volume=55)
    assert desk.last("onVolumeChanged") == {"volume": 55, "muted": False}


def test_the_buttons_of_the_app(desk):
    cast(desk)
    desk.told.clear()
    desk.hear("pause")
    desk.hear("play")
    desk.hear("seekTo", newTime="61.2")
    desk.hear("setVolume", volume="130", muted="false")
    desk.hear("previous")  # there is none
    desk.hear("next")
    desk.hear("stopVideo")
    assert desk.told == [("pause",), ("resume",), ("seek", 61), ("volume", 100), ("play", WATCH + TWO, 0), ("stop",)]


def test_the_queue_goes_on_to_its_end(desk):
    cast(desk, TWO)
    assert not desk.receiver.goes_on_after(ONE)
    assert desk.receiver.goes_on_after(TWO)
    assert desk.told[-1] == ("play", WATCH + THREE, 0)
    assert not desk.receiver.goes_on_after(THREE)
    desk.hear("updatePlaylist", listId="RQ", videoIds=f"{THREE},{ONE}")
    assert desk.receiver.goes_on_after(THREE)
    assert desk.told[-1] == ("play", WATCH + ONE, 0)


def test_the_same_video_again_does_not_start_over(desk):
    cast(desk)
    cast(desk, queue=(TWO, ONE))
    assert len(desk.told) == 1
    assert desk.last("onHasPreviousNextChanged") == {"hasPrevious": True, "hasNext": False}


def test_a_cast_that_ends_in_the_game_ends_in_the_app(desk):
    cast(desk)
    desk.show("playing", 5)
    desk.show("none", video="")
    assert desk.last("nowPlaying") == {} and desk.last("onStateChange")["state"] == -1
    cast(desk)
    desk.receiver.refused()
    assert desk.last("nowPlaying") == {}


def test_what_the_phone_in_the_game_casts_shows_in_the_app(desk):
    desk.show("playing", 5, THREE)
    assert desk.last("nowPlaying")["videoId"] == THREE
    assert desk.last("onHasPreviousNextChanged") == {"hasPrevious": False, "hasNext": False}


def test_phones_come_and_go(desk):
    phone = {"type": "REMOTE_CONTROL", "id": "p", "name": "Pixel"}
    screen = {"type": "LOUNGE_SCREEN", "id": "s", "name": "TV"}
    desk.hear("loungeStatus", devices=json.dumps([screen, phone]))
    assert desk.linked == [["Pixel"]]
    cast(desk)
    desk.told.clear()
    desk.hear("loungeStatus", devices=json.dumps([screen]), connectionEventDetails=json.dumps({"deviceId": "p", "ui": "false"}))
    assert desk.told == [] and desk.linked[-1] == []  # it fell asleep
    desk.hear("loungeStatus", devices=json.dumps([screen, phone]))
    desk.hear("loungeStatus", devices=json.dumps([screen]), connectionEventDetails=json.dumps({"deviceId": "p", "ui": "true"}))
    assert desk.told == [("stop",)]


def test_only_what_looks_like_a_video_is_played(desk):
    desk.hear("setPlaylist", videoId="x\ty z", videoIds="../../etc", listId="RQ")
    assert desk.told == [("stop",)]
