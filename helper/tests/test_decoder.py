import array
import math
import subprocess

from larp_tv.decoder import Decoder
from larp_tv.stream import Input, Stream

SECOND = 48000 * 4


def test_quiet_surround_sound_is_as_loud_as_youtube(tmp_path):
    """The voices of a film are in the middle one of six channels, 40 dB under the loudest a file can hold."""
    path = str(tmp_path / "film.mkv")
    voice = "sine=440:d=6,volume=0.08,pan=5.1|FC=c0"  # ffmpeg's sine is at 1/8
    command = ["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=lime:s=320x240:r=25:d=6", "-f", "lavfi", "-i", voice]
    subprocess.run([*command, "-c:v", "ffv1", "-c:a", "pcm_s16le", path], check=True)
    film = Input(path, "", False)
    playing = Decoder(Stream("Film", False, film, film, even_loudness=True))
    sound = array.array("h", b"".join(bytes(sound) for sound, _ in playing.ticks())[SECOND * 2 : SECOND * 4])
    playing.close()
    level = 20 * math.log10(math.sqrt(sum(s * s for s in sound) / len(sound)) / 32768)
    assert -20 < level < -12
