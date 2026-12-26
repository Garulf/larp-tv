import json
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

import pytest

from larp_tv.plex import Plex
from larp_tv.youtube import YouTube

FAKE = """
import json, pathlib, sys, time
answers = json.loads(pathlib.Path({answers!r}).read_text())
answer = answers.get(sys.argv[-1])
if isinstance(answer, list):  # a new answer each time
    asked = pathlib.Path({answers!r} + ".asked")
    count = len(asked.read_text()) if asked.exists() else 0
    asked.write_text("x" * (count + 1))
    answer = answer[min(count, len(answer) - 1)]
if answer == "hang":
    time.sleep(60)
if answer is None:
    sys.exit("ERROR: [youtube] not found")
print(json.dumps(answer))
"""


@pytest.fixture
def youtube(tmp_path):
    """A factory of YouTube objects that answer from a dict of address to yt-dlp output."""

    def make(answers):
        (tmp_path / "answers.json").write_text(json.dumps(answers))
        script = tmp_path / "yt-dlp.py"
        script.write_text(FAKE.format(answers=str(tmp_path / "answers.json")))
        return lambda: YouTube((sys.executable, str(script)))

    return make


@pytest.fixture(scope="session")
def clips(tmp_path_factory):
    folder = tmp_path_factory.mktemp("clips")

    def make(name, color, seconds, sound=True):
        path = folder / f"{name}.mkv"
        command = ["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", f"color={color}:s=320x240:r=25:d={seconds}"]
        if sound:
            command += ["-f", "lavfi", "-i", f"sine=440:d={seconds}", "-map", "0", "-map", "1", "-map", "1"]
        subprocess.run([*command, "-c:v", "ffv1", "-c:a", "pcm_s16le", str(path)], check=True)
        return str(path)

    return {
        "red": make("red", "red", 1),
        "blue": make("blue", "blue", 1),
        "mute": make("mute", "lime", 1, sound=False),
        "green": make("green", "lime", 4),
        "long": make("long", "lime", 6, sound=False),
    }


def answer(path, title, live=False, sound=True):
    return {
        "title": title,
        "live_status": "is_live" if live else "not_live",
        "url": path,
        "vcodec": "ffv1",
        "acodec": "pcm" if sound else "none",
        "protocol": "file",
    }


TOKEN = "s3cret-t0ken"
SDR = {"streamType": 1, "codec": "h264", "width": 320, "colorTrc": "bt709"}
FRENCH = {"streamType": 2, "codec": "aac", "languageCode": "fra"}
ENGLISH = {"streamType": 2, "codec": "aac", "languageCode": "eng", "selected": True}
SUBTITLES = {"streamType": 3, "codec": "ass", "selected": True}


def programme(key, title, **more):
    return {"ratingKey": key, "title": title, "duration": 60000, "type": "movie", **more}


def episode(key, show, number, title):
    return programme(key, title, type="episode", grandparentTitle=show, parentIndex=1, index=number)


RED = [
    {**episode("101", "Red Show", 1, "Rouge"), "art": "/art/10", "thumb": "/thumb/101"},
    episode("102", "Red Show", 2, "Crimson"),
]
BLUE = [episode("111", "Blue, Green & Co", 1, "Azure")]
SHORT = [{**episode(key, "Short Show", n, "Lime"), "duration": 4000} for n, key in enumerate(("121", "122", "123"), 1)]
LIKED = {"rating": 8.1, "audienceRating": 7.0}
FILMS = [
    programme("201", "Red Film", year=1999, art="/art/201", thumb="/thumb/201", **LIKED),
    programme("202", "Blue Film"),
    programme("203", "Green Film"),
]
PANNED = [
    programme("211", "Liked by Viewers Only", rating=1.7, audienceRating=9.0),
    programme("212", "Liked by Critics Only", rating=9.0, audienceRating=6.9),
    programme("213", "Rated by Viewers Only", audienceRating=9.0),
]
SHOWS = [
    {"ratingKey": "10", "title": "Red Show", "type": "show"},
    {"ratingKey": "11", "title": "Blue, Green & Co", "type": "show"},
    {"ratingKey": "12", "title": "Short Show", "type": "show"},
]
STREAMS = {"202": [{**SDR, "width": 3840, "colorTrc": "smpte2084"}, ENGLISH], "203": [SDR, SUBTITLES]}


def plex_answer(path, query):
    """The parts of a Plex server's answers that the helper reads."""
    kind = query.get("type")
    if path.startswith("/library/metadata/") and path.count("/") == 3:
        key = path.rsplit("/", 1)[1]
        part = {"key": f"/library/parts/{key}/file.mkv", "Stream": STREAMS.get(key, [SDR, FRENCH, ENGLISH])}
        found = next(p for p in [*RED, *BLUE, *SHORT, *FILMS] if p["ratingKey"] == key)
        return {"Metadata": [{**found, "Media": [{"Part": [part]}]}]}
    if path == "/library/sections/2/all" and kind == "4":
        return {"Metadata": RED if query.get("show.genre") else [*RED, *BLUE]}
    if path == "/library/sections/1/all" and query.get("genre") == "9":
        return {"Metadata": FILMS[1:]}
    if path == "/library/sections/1/all":
        return {"Metadata": [FILMS[0], *PANNED] if query.get("genre") == "7" else FILMS}
    return {
        "/library/sections": {
            "Directory": [
                {"key": "1", "title": "Films", "type": "movie"},
                {"key": "2", "title": "Series", "type": "show"},
                {"key": "3", "title": "Songs", "type": "artist"},
            ]
        },
        "/library/sections/2/all": {"Metadata": SHOWS},
        "/library/sections/1/genre": {"Directory": [{"key": "7", "title": "Comedy"}, {"key": "9", "title": "Home Video"}]},
        "/library/sections/2/genre": {"Directory": [{"key": "8", "title": "Drama"}]},
        "/library/sections/1/collections": {"Metadata": [{"ratingKey": "50", "title": "Best of"}]},
        "/library/sections/2/collections": {"Metadata": [{"ratingKey": "51", "title": "Colours"}]},
        "/library/collections/50/children": {"Metadata": FILMS[:2]},
        "/library/collections/51/children": {"Metadata": SHOWS[:1]},
        "/library/metadata/10/allLeaves": {"Metadata": RED},
        "/library/metadata/11/allLeaves": {"Metadata": BLUE},
        "/library/metadata/12/allLeaves": {"Metadata": SHORT},
        "/video/:/transcode/universal/decision": {"generalDecisionCode": 1001},
        "/video/:/transcode/universal/stop": {},
    }[path]


@pytest.fixture
def plex(tmp_path, clips):
    """A factory of Plex objects that ask a small server of our own. plex.asked is what it was asked for."""
    asked = []
    films = {"201": clips["red"], "101": clips["red"], "102": clips["blue"], "202": clips["green"], "203": clips["long"]}
    films |= dict.fromkeys(("121", "122", "123"), clips["green"])

    class Server(BaseHTTPRequestHandler):
        def do_GET(self):
            asked.append(self.path)
            parts = urlsplit(self.path)
            query = {name: values[0] for name, values in parse_qs(parts.query).items()}
            if parts.path.startswith("/library/metadata/"):
                time.sleep(make.seconds_to_answer)
            if self.headers["X-Plex-Token"] != TOKEN:
                return self.send_error(401)
            if parts.path.startswith("/library/parts/"):
                return self.file(Path(films[parts.path.split("/")[3]]).read_bytes())
            if parts.path == "/photo/:/transcode":
                return self.file(Path(clips["blue"]).read_bytes())
            if parts.path.endswith("/universal/start"):
                return self.file(Path(films[query["path"].rsplit("/", 1)[1]]).read_bytes())
            content = json.dumps({"MediaContainer": plex_answer(parts.path, query)}).encode()
            self.answer(200, content)

        def file(self, content):
            first = int((self.headers["Range"] or "bytes=0-").removeprefix("bytes=").split("-")[0])
            self.answer(206, content[first:], ("Content-Range", f"bytes {first}-{len(content) - 1}/{len(content)}"))

        def answer(self, code, content, *headers):
            self.send_response(code)
            for name, value in (("Content-Length", str(len(content))), ("Accept-Ranges", "bytes"), *headers):
                self.send_header(name, value)
            self.end_headers()
            try:
                self.wfile.write(content)
            except ConnectionError:
                pass

        def log_message(self, *_):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()

    def make(token=TOKEN):
        settings = tmp_path / "plex.txt"
        settings.write_text(f"address = http://127.0.0.1:{server.server_port}/\ntoken = {token}\n")
        return Plex(settings)

    make.asked = asked
    make.seconds_to_answer = 0
    yield make
    server.shutdown()
    server.server_close()
