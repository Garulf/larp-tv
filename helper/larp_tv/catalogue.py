"""What each channel has, and the preview pictures of its videos for the phone in the game."""

import subprocess
import time
from collections import OrderedDict

from .channels import Channel
from .plex import Plex
from .stream import Item, LookupFailed
from .youtube import YouTube

LISTED_SECONDS = 600
PICTURE_WIDTH, PICTURE_HEIGHT = 192, 108
PICTURE_BYTES = PICTURE_WIDTH * PICTURE_HEIGHT * 4
MOST_PICTURES = 400  # 33 MB
SHRINK_SECONDS = 15
FILL = f"scale={PICTURE_WIDTH}:{PICTURE_HEIGHT}:force_original_aspect_ratio=increase,crop={PICTURE_WIDTH}:{PICTURE_HEIGHT}"


class Catalogue:
    """Kept while the helper runs and shared by everyone who asks."""

    def __init__(self):
        self._listings: dict[str, tuple[float, list[Item]]] = {}
        self._items: dict[str, Item] = {}
        self._pictures: OrderedDict[str, bytes] = OrderedDict()

    def programmes(self, channel: Channel, youtube: YouTube, plex: Plex) -> list[Item]:
        source = channel.source
        made, items = self._listings.get(source.url, (0.0, []))
        if items and time.time() - made < LISTED_SECONDS:
            return items
        if source.kind == "video":
            return []
        items = (plex if source.kind == "plex" else youtube).items(source)
        self._listings[source.url] = time.time(), items
        self._items.update((item.url, item) for item in items)
        return items

    def item(self, url: str) -> Item | None:
        return self._items.get(url)

    def let_in(self, item: Item) -> None:
        self._items.setdefault(item.url, item)

    def picture(self, url: str, youtube: YouTube) -> bytes:
        """PICTURE_BYTES of BGRA. Raises LookupFailed when there is none."""
        if picture := self._pictures.get(url):
            return picture
        item = self.item(url)
        if not item:
            raise LookupFailed("nothing on the list has that address")
        picture = shrink(youtube.picture(item))
        self._pictures[url] = picture
        if len(self._pictures) > MOST_PICTURES:
            self._pictures.popitem(last=False)
        return picture


def shrink(file: bytes) -> bytes:
    command = ["ffmpeg", "-v", "error", "-i", "pipe:0", "-frames:v", "1", "-vf", FILL, "-f", "rawvideo", "-pix_fmt", "bgra", "-"]
    try:
        pixels = subprocess.run(command, input=file, capture_output=True, timeout=SHRINK_SECONDS).stdout
    except subprocess.TimeoutExpired:
        pixels = b""
    if len(pixels) != PICTURE_BYTES:
        raise LookupFailed("the preview picture could not be read")
    return pixels
