import json
import socket
import stat
import time
from http.client import HTTPConnection

import pytest
from fake_youtube import Lounges, framed

from larp_tv.app_link import AppLink, AppSettings
from larp_tv.dial import SERVICE
from larp_tv.lounge import Lounge, Parts

VIDEO = "aaaaaaaaaaa"


def until(true, seconds=5):
    end = time.monotonic() + seconds
    while not true():
        assert time.monotonic() < end, "it took too long"
        time.sleep(0.01)


@pytest.fixture
def lounges():
    made = Lounges()
    yield made
    made.to_tv.put(None)
    made.server.shutdown()
    made.server.server_close()


@pytest.fixture
def link(lounges, tmp_path):
    told, linked = [], []
    made = AppLink(
        AppSettings(tmp_path / "screen.json", "Test TV", youtube=lounges.address),
        lambda *words: told.append(words),
        linked.append,
    )
    made.told, made.linked = told, linked
    made.start()
    yield made
    made.stop()


def test_messages_are_cut_out_wherever_the_answer_breaks():
    sent = framed([[3, ["noop"]], [4, ["setVolume", {"volume": "3é"}]]]) + framed([[5, ["c", "x", 8]]])
    parts, heard = Parts(), []
    for n in range(len(sent)):
        heard += parts.feed(sent[n : n + 1])
    assert heard == [(3, "noop", {"value": None}), (4, "setVolume", {"volume": "3é"}), (5, "c", {"value": "x"})]


def test_a_code_links_and_what_the_app_says_arrives(lounges, link, tmp_path):
    assert link.code() == "123456789012"
    assert stat.S_IMODE((tmp_path / "screen.json").stat().st_mode) == 0o600
    phone = json.dumps([{"type": "REMOTE_CONTROL", "id": "p", "name": "Pixel"}])
    lounges.to_tv.put(["loungeStatus", {"devices": phone}])
    lounges.to_tv.put(["setPlaylist", {"videoId": VIDEO, "videoIds": VIDEO, "listId": "RQ"}])
    until(lambda: link.told)
    assert link.linked == [["Pixel"]] and link.told[0][0] == "play"
    until(lambda: "nowPlaying" in lounges.names())
    offsets = [offset for _, offset, _ in lounges.said]
    assert offsets == list(range(len(offsets)))


def test_it_goes_on_when_youtube_ends_the_answer(lounges, link):
    link.code()
    lounges.to_tv.put(["pause", {}])
    until(lambda: link.told == [("pause",)])
    lounges.to_tv.put(None)
    lounges.to_tv.put(["play", {}])
    until(lambda: link.told == [("pause",), ("resume",)])
    assert lounges.sessions == 1


def test_a_lost_session_is_begun_again(lounges, link, monkeypatch):
    monkeypatch.setattr("larp_tv.lounge.RETRY_SECONDS", (0.05,))
    link.code()
    lounges.refuses_once.set()
    lounges.to_tv.put(["getVolume", {}])
    until(lambda: lounges.sessions == 2)
    lounges.to_tv.put(["pause", {}])
    until(lambda: ("pause",) in link.told)


def test_it_is_the_same_tv_the_next_time_until_youtube_forgets_it(lounges, tmp_path):
    for known, wanted in ((True, 1), (False, 3)):
        if not known:
            lounges.made += 1  # so that the kept one is not the one YouTube knows
        tv = Lounge(tmp_path / "screen.json", "Test TV", lambda *_: None, lounges.address)
        tv.start()
        tv.code()
        assert lounges.made == wanted
        tv.stop()
        until(lambda: "loungeScreenDisconnected" in lounges.names())
        lounges.said.clear()
        lounges.to_tv.put(None)
        time.sleep(0.1)
        while not lounges.to_tv.empty():
            lounges.to_tv.get()


def test_the_tv_is_behind_the_cast_icon(lounges, tmp_path):
    with socket.create_server(("127.0.0.1", 0)) as free:
        port = free.getsockname()[1]
    settings = AppSettings(tmp_path / "screen.json", "Tom & Jerry", port, lounges.address, search_port=0)
    link = AppLink(settings, lambda *_: None, lambda _: None)
    link.start()
    try:
        phone = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        phone.settimeout(5)
        search = f'M-SEARCH * HTTP/1.1\r\nMAN: "ssdp:discover"\r\nST: {SERVICE}\r\n\r\n'
        phone.sendto(search.encode(), ("127.0.0.1", link._dial.search_port))
        answer = phone.recv(4096).decode()
        assert answer.startswith("HTTP/1.1 200 OK\r\n") and f"ST: {SERVICE}\r\n" in answer
        assert f"LOCATION: http://127.0.0.1:{port}/tv.xml\r\n" in answer

        def ask(method, path, body=None, **headers):
            connection = HTTPConnection("127.0.0.1", port, timeout=5)
            connection.request(method, path, body, headers)
            reply = connection.getresponse()
            return reply.status, reply.headers, reply.read().decode()

        status, headers, device = ask("GET", "/tv.xml")
        assert status == 200 and headers["Application-URL"] == f"http://127.0.0.1:{port}/apps/" and "Tom &amp; Jerry" in device
        assert "<state>stopped</state>" in ask("GET", "/apps/YouTube")[2]
        app = {"Origin": "package:com.google.android.youtube"}
        assert ask("POST", "/apps/YouTube", "pairingCode=abc-1&theme=m", **app)[0] == 503
        assert ask("POST", "/apps/YouTube", "pairingCode=abc-1&theme=cl", Origin="https://evil.example")[0] == 404
        assert ask("GET", "/apps/Netflix")[0] == 404
        status, headers, _ = ask("POST", "/apps/YouTube", "pairingCode=abc-1&theme=cl&dialLaunch=watch", **app)
        assert status == 201 and headers["Location"].endswith("/apps/YouTube/run")
        until(lambda: lounges.registered == [("abc-1", "screen1")])

        # The app asks again and again, and takes the TV for gone when it hears "stopped".
        def says_it_runs():
            state = ask("GET", "/apps/YouTube", **app)[2]
            return "<state>running</state>" in state and "<screenId>screen1</screenId>" in state and 'rel="run"' in state

        assert says_it_runs()
        phone_list = json.dumps([{"type": "REMOTE_CONTROL", "id": "p", "name": "Pixel"}])
        lounges.to_tv.put(["loungeStatus", {"devices": phone_list}])
        until(lambda: link.receiver.in_use)
        link._expected_until = 0
        assert says_it_runs()
        lounges.to_tv.put(["loungeStatus", {"devices": "[]"}])
        until(lambda: not link.receiver.in_use)
        assert "<state>stopped</state>" in ask("GET", "/apps/YouTube", **app)[2]
    finally:
        link.stop()
