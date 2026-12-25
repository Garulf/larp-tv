import json
import subprocess
import sys

import pytest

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
            command += ["-f", "lavfi", "-i", f"sine=440:d={seconds}"]
        subprocess.run([*command, "-c:v", "ffv1", "-c:a", "pcm_s16le", str(path)], check=True)
        return str(path)

    return {
        "red": make("red", "red", 1),
        "blue": make("blue", "blue", 1),
        "mute": make("mute", "lime", 1, sound=False),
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
