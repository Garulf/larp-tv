"""Stands in for the helper in a test: two channels made of signals that can be measured in a recording.

"Noise" is the same steady noise all the time (440 Hz and white noise, as in harness/remote/sound_probe.cpp). "Clap" is black and
silent, with a white picture and a beep for the first tenth of each second.
Usage: python3 pattern.py --port N
"""

import argparse
import math
import random
import socket
import struct
import threading
import time

RATE, SAMPLES, PIXELS = 48000, 1600, 1280 * 720
HEADER = struct.Struct("<4sII")
CHANNELS = {"noise": "Noise", "clap": "Clap"}


def sound(tone, noise):
    dice, frames = random.Random(1), []
    for i in range(RATE):
        value = int(tone * math.sin(2 * math.pi * 440 * i / RATE) + noise * dice.uniform(-1, 1))
        frames.append(struct.pack("<hh", value, value))
    return [b"".join(frames[at : at + SAMPLES]) for at in range(0, RATE, SAMPLES)]


NOISE, BEEP, SILENCE = sound(3000, 3000), sound(12000, 0), bytes(SAMPLES * 4)
GREY, WHITE, BLACK = (bytes([level, level, level, 255]) * PIXELS for level in (90, 255, 0))


class Viewer:
    def __init__(self, connection):
        self.connection, self.generation, self.lock = connection, 0, threading.Lock()

    def send(self, kind, generation, *parts):
        with self.lock:
            self.connection.sendall(HEADER.pack(kind, generation, sum(map(len, parts))))
            for part in parts:
                self.connection.sendall(part)

    def play(self, generation, name):
        at = 0
        while self.generation == generation:
            if name == "clap":
                content = (BEEP[at % 30], WHITE) if at % 30 < 3 else (SILENCE, BLACK)
            else:
                content = NOISE[at % 30], GREY
            self.send(b"T\0\0\0", generation, *content)
            at += 1

    def follow(self):
        for line in self.connection.makefile("r"):
            command, *words = line.split()
            print(time.strftime("%T"), line.strip(), flush=True)
            if command == "list":
                self.send(b"L\0\0\0", 0, "\n".join(f"{url}\t{name}" for url, name in CHANNELS.items()).encode())
            elif command in ("tune", "stop"):
                self.generation = int(words[0])
                if command == "tune":
                    threading.Thread(target=self.play, args=(self.generation, words[1]), daemon=True).start()


def main():
    options = argparse.ArgumentParser()
    options.add_argument("--port", type=int, required=True)
    options.add_argument("--channels")
    listener = socket.create_server(("127.0.0.1", options.parse_args().port))
    while True:
        connection, _ = listener.accept()
        print("connected", flush=True)
        try:
            Viewer(connection).follow()
        except OSError as gone:
            print(gone, flush=True)


main()
