"""Writes a tree of elements in RBF0, the format the game keeps its screens in."""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

STRUCT, INT, TRUE, FALSE, FLOAT, _VECTOR, STRING = range(7)
CLOSE, DATA, VERSION = 0xFFFF, 0xFFFD, 0xFFFB


@dataclass
class Element:
    """An element with a word, children, or a single number or yes/no as its VALUE."""

    name: str
    attributes: dict[str, str] = field(default_factory=dict)
    children: list[Element] = field(default_factory=list)
    word: str | None = None
    value: bool | int | float | None = None


class _Writer:
    def __init__(self) -> None:
        self.out = bytearray(b"RBF0" + struct.pack("<HH", VERSION, 1))
        self.names: dict[str, int] = {}

    def token(self, kind: int, name: str) -> None:
        is_new = name not in self.names
        index = self.names.setdefault(name, len(self.names))
        self.out += struct.pack("<H", index | kind << 12)
        if is_new:
            self.out += struct.pack("<H", len(name)) + name.encode()

    def element(self, element: Element) -> None:
        value = element.value
        if value is not None:
            if isinstance(value, bool):
                self.token(TRUE if value else FALSE, element.name)
            elif isinstance(value, int):
                self.token(INT, element.name)
                self.out += struct.pack("<q", value)
            else:
                self.token(FLOAT, element.name)
                self.out += struct.pack("<d", value)
            return
        self.token(STRUCT, element.name)
        self.out += struct.pack("<HHH", 0, 0, len(element.attributes))
        for name, word in element.attributes.items():
            self.token(STRING, name)
            self.out += struct.pack("<H", len(word)) + word.encode()
        if element.word is not None:
            data = element.word.encode() + b"\0"
            self.out += struct.pack("<HI", DATA, len(data)) + data
        for child in element.children:
            self.element(child)
        self.out += struct.pack("<H", CLOSE)


def write(root: Element) -> bytes:
    writer = _Writer()
    writer.element(root)
    return bytes(writer.out)


_MASK = (1 << 64) - 1


def _turned(value: int, bits: int) -> int:
    return (value << bits | value >> (64 - bits)) & _MASK


def _mixed(value: int) -> int:
    value = (value ^ value >> 33) * 0xFF51AFD7ED558CCD & _MASK
    value = (value ^ value >> 33) * 0xC4CEB9FE1A85EC53 & _MASK
    return value ^ value >> 33


def name64(name: str) -> int:
    """The key the game has for a picture's name: the first half of the 128 bits of MurmurHash3 for x64."""
    data = name.lower().encode()
    one, two = 0x87C37B91114253D5, 0x4CF5AD432745937F
    first = second = 0
    for at in range(0, len(data) // 16 * 16, 16):
        low, high = struct.unpack_from("<QQ", data, at)
        first ^= _turned(low * one & _MASK, 31) * two & _MASK
        first = ((_turned(first, 27) + second) * 5 + 0x52DCE729) & _MASK
        second ^= _turned(high * two & _MASK, 33) * one & _MASK
        second = ((_turned(second, 31) + first) * 5 + 0x38495AB5) & _MASK
    rest = data[len(data) // 16 * 16 :]
    low, high = struct.unpack("<QQ", rest.ljust(16, b"\0"))
    second ^= _turned(high * two & _MASK, 33) * one & _MASK
    first ^= _turned(low * one & _MASK, 31) * two & _MASK
    first, second = first ^ len(data), second ^ len(data)
    first = (first + second) & _MASK
    second = (second + first) & _MASK
    return (_mixed(first) + _mixed(second)) & _MASK
