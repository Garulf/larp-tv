"""Plays the part of YouTube's app on a real phone, to try the link with the real YouTube.

Usage: harness/app_phone.py KEPT [code=CODE | icon=HOST:PORT] "SECONDS MESSAGE [KEY=VALUE ...]" ...
CODE is what the TV shows. It is only needed once: KEPT is the file that remembers the TV. Each message is sent that many
seconds after the one before it, and what the TV says is printed all along. With icon= it chooses the TV as a phone in the same
network does with the cast icon, without a code. Example:
  harness/app_phone.py build/app-phone.json code=123456789012 "0 setPlaylist videoId=ID videoIds=ID,ID" "9 pause" "5 play"
"""

import json
import sys
import threading
import time
import uuid
from pathlib import Path
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "helper"))
from larp_tv.lounge import AGENT, YOUTUBE, Parts

NAME = "Test phone"


def ask(path, form=None, seconds=20):
    data = None if form is None else urlencode(form).encode()
    return urlopen(Request(f"{YOUTUBE}/api/lounge/{path}", data, {"User-Agent": AGENT}), timeout=seconds)


def choose(place):
    """What the cast icon does: makes up a code, leaves it with the TV and waits until YouTube knows it."""
    code = str(uuid.uuid4())
    urlopen(Request(f"http://{place}/apps/YouTube", urlencode({"pairingCode": code, "theme": "cl"}).encode()), timeout=5).close()
    for _ in range(20):
        time.sleep(0.5)
        try:
            return json.loads(ask("pairing/get_screen", {"pairing_code": code}).read())["screen"]
        except HTTPError:
            continue
    sys.exit("YouTube never heard of the code")


def keep(kept, found):
    kept.write_text(json.dumps({"token": found["loungeToken"], "id": str(uuid.uuid4())}))
    print(f"{now()} linked to", found.get("name"), flush=True)


def now():
    return f"{time.time():.2f} {time.strftime('%H:%M:%S')}"


def show(name, content):
    if name not in ("noop", "c", "S"):
        print(f"{now()} TV: {name} {json.dumps(content, ensure_ascii=False)[:300]}", flush=True)


def listen(session, last):
    parts = Parts()
    with ask("bc/bind?" + urlencode({**session, "RID": "rpc", "CI": 0, "TYPE": "xmlhttp", "AID": last}), seconds=120) as answer:
        while data := answer.read1(65536):
            for _, name, content in parts.feed(data):
                show(name, content)


def main():
    kept, *messages = sys.argv[1:]
    kept = Path(kept)
    if messages and messages[0].startswith("code="):
        found = json.loads(ask("pairing/get_screen", {"pairing_code": messages.pop(0)[5:]}).read())["screen"]
        keep(kept, found)
    elif messages and messages[0].startswith("icon="):
        print(f"{now()} phone: chooses the TV", flush=True)
        keep(kept, choose(messages.pop(0)[5:]))
    phone = json.loads(kept.read_text())
    who = {"device": "REMOTE_CONTROL", "id": phone["id"], "name": NAME, "app": "web", "theme": "cl", "mdx-version": 3}
    hello = {**who, "capabilities": "que,dsdtr,atp", "method": "getNowPlaying", "ui": "false", "loungeIdToken": phone["token"]}
    session = {"name": NAME, "loungeIdToken": phone["token"], "VER": 8, "v": 2}
    last = 0
    for number, name, content in Parts().feed(ask("bc/bind?RID=1&VER=8&CVER=1", hello).read()):
        last = max(last, number)
        if name in ("c", "S"):
            session["SID" if name == "c" else "gsessionid"] = content["value"]
        show(name, content)
    threading.Thread(target=listen, args=(session, last), daemon=True).start()
    for count, message in enumerate(messages):
        seconds, name, *values = message.split()
        time.sleep(float(seconds))
        form = {"count": 1, "ofs": count, "req0__sc": name} | {
            f"req0_{key}": v for key, v in (value.split("=", 1) for value in values)
        }
        print(f"{now()} phone: {name} {' '.join(values)}", flush=True)
        ask("bc/bind?" + urlencode({**session, "RID": count + 2, "AID": last}), form).read()
    time.sleep(5)


main()
