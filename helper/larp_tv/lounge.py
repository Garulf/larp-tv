"""Our TV as YouTube knows it: a "lounge screen", which YouTube's own phone app can link to and control.

YouTube passes on what the phone and the TV say to each other. The TV hears it from an answer that never ends and says its
own part in requests. There is no official description; this follows https://github.com/patrickkfkan/yt-cast-receiver.
"""

import codecs
import json
import logging
import os
import queue
import random
import re
import threading
import uuid
from collections.abc import Callable, Iterator
from dataclasses import dataclass
from http.client import HTTPConnection, HTTPException, HTTPSConnection
from pathlib import Path
from urllib.parse import urlencode, urlsplit

YOUTUBE = "https://www.youtube.com"
APP, THEME = "larp-tv", "cl"
AGENT = "Mozilla/5.0"
ANSWER_SECONDS = 20
SILENT_SECONDS = 90  # YouTube says something at least twice a minute
RETRY_SECONDS = (2, 5, 15, 60)
DEVICE = {
    "brand": "Generic",
    "model": "SmartTV",
    "year": 0,
    "os": "Linux",
    "osVersion": "1",
    "chipset": "",
    "clientName": "TVHTML5",
    "dialAdditionalDataSupportLevel": "unsupported",
    "mdxDialServerType": "MDX_DIAL_SERVER_TYPE_UNKNOWN",
}
START = re.compile(r"\s*\d+\s*\n\s*(?=\[)")

log = logging.getLogger("larp-tv")

Heard = tuple[str, dict]
Said = tuple[str, dict]


class NoAnswer(Exception):
    pass


@dataclass(frozen=True)
class Screen:
    """What makes this the same TV tomorrow. With the secret anyone can pose as it, so it is only for the user's eyes."""

    id: str
    secret: str
    device: str

    @staticmethod
    def load(path: Path) -> "Screen | None":
        try:
            return Screen(**json.loads(path.read_text()))
        except (OSError, ValueError, TypeError):
            return None

    def save(self, path: Path) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as file:
            os.fchmod(file.fileno(), 0o600)  # also when the file was there
            json.dump(self.__dict__, file)


class Parts:
    """Cuts what YouTube sends into its messages: a length, a line break and a JSON list, again and again."""

    def __init__(self):
        self._text = ""
        self._decode = codecs.getincrementaldecoder("utf-8")().decode

    def feed(self, data: bytes) -> Iterator[tuple[int, str, dict]]:
        self._text += self._decode(data)
        while start := START.match(self._text):
            try:
                messages, end = json.JSONDecoder().raw_decode(self._text, start.end())
            except ValueError:
                return  # the rest is still to come
            self._text = self._text[end:]
            for number, (name, *content) in messages:
                yield (
                    number,
                    name,
                    content[0] if content and isinstance(content[0], dict) else {"value": next(iter(content), None)},
                )


class Lounge:
    """Linked to YouTube from start() to stop(). HEARD gets each message for the TV, on a thread of ours."""

    def __init__(self, path: Path, name: str, heard: Callable[[str, dict], None], youtube: str = YOUTUBE):
        self._path, self._name, self._heard, self._youtube = path, name, heard, urlsplit(youtube)
        self._screen: Screen | None = None
        self._token = ""
        self._session: dict[str, str] = {}
        self._request = self._last_heard = self._said = 0
        self._to_say: queue.Queue[tuple[Said, ...] | None] = queue.Queue()
        self._stopped, self._ready = threading.Event(), threading.Event()
        self._listening: HTTPConnection | None = None

    def start(self) -> None:
        threading.Thread(target=self._run, daemon=True).start()
        threading.Thread(target=self._keep_saying, daemon=True).start()

    def stop(self) -> None:
        self.say(("loungeScreenDisconnected", {}))
        self._to_say.put(None)
        self._stopped.set()
        self._hang_up()

    def say(self, *messages: Said) -> None:
        if messages:
            self._to_say.put(messages)

    def code(self) -> str:
        """A code for "Link with TV code" in the app, good for five minutes."""
        if not self._ready.wait(ANSWER_SECONDS):
            raise NoAnswer("YouTube can't be reached")
        code = self._ask("pairing/get_pairing_code?ctx=pair", {**self._identity(), "lounge_token": self._token}).strip()
        if not re.fullmatch(r"\d{9,15}", code):
            raise NoAnswer("YouTube gave no code")
        return code

    def register(self, code: str) -> None:
        """Lets the phone in that chose this TV from its list, with the code it made up."""
        if not self._ready.wait(ANSWER_SECONDS):
            raise NoAnswer("YouTube can't be reached")
        self._ask("pairing/register_pairing_code", {**self._identity(), "pairing_code": code})

    @property
    def screen_id(self) -> str:
        return self._screen.id if self._screen else ""

    def _identity(self) -> dict[str, str]:
        screen = self._screen
        return {
            "access_type": "permanent",
            "app": APP,
            "screen_id": screen.id,
            "screen_name": self._name,
            "device_id": screen.device,
            "screenId": screen.id,
            "screenIdSecret": screen.secret,
        }

    def _run(self) -> None:
        failures = 0
        while not self._stopped.is_set():
            try:
                self._begin()
                self._ready.set()
                failures = 0
                while not self._stopped.is_set():
                    self._listen()
                    if not self._ready.is_set():
                        raise NoAnswer("it takes no messages")
            except (NoAnswer, OSError, HTTPException, ValueError, KeyError) as reason:
                if self._stopped.is_set():
                    return
                self._ready.clear()
                pause = RETRY_SECONDS[min(failures, len(RETRY_SECONDS) - 1)]
                failures += 1
                log.info("the link to YouTube's app is down, again in %d s: %s", pause, reason)
                self._stopped.wait(pause)

    def _begin(self) -> None:
        self._screen = self._screen or Screen.load(self._path)
        token = self._find_token() if self._screen else ""
        if not token:
            made = json.loads(self._ask("pairing/generate_screen_id?enable_screen_id_secret_generation=true"))
            self._screen = Screen(made["screenId"], made["screenIdSecret"], str(uuid.uuid4()))
            self._screen.save(self._path)
            token = self._find_token()
        if not token:
            raise NoAnswer("YouTube knows no such TV")
        self._token = token
        self._session, self._last_heard, self._said = {}, 0, 0
        self._request = random.randint(41000, 49999)
        answer = self._ask(self._bind(CVER=1, deviceInfo=json.dumps(DEVICE)), {"count": 0})
        waiting = []
        for number, name, content in Parts().feed(answer.encode()):
            self._last_heard = max(self._last_heard, number)
            if name == "c":
                self._session["SID"] = content["value"]
            elif name == "S":
                self._session["gsessionid"] = content["value"]
            else:
                waiting.append((name, content))
        if len(self._session) < 2:
            raise NoAnswer("YouTube began no session")
        for name, content in waiting:
            self._pass_on(name, content)

    def _find_token(self) -> str:
        screens = json.loads(self._ask("pairing/get_lounge_token_batch", {"screen_ids": self._screen.id})).get("screens") or [{}]
        return screens[0].get("loungeToken", "")

    def _bind(self, **more) -> str:
        self._request += "RID" not in more
        return "bc/bind?" + urlencode(
            {
                "device": "LOUNGE_SCREEN",
                "id": self._screen.device,
                "obfuscatedGaiaId": "",
                "name": self._name,
                "app": APP,
                "theme": THEME,
                "capabilities": "dsp,mic,dpa,ntb",
                "cst": "m",
                "mdxVersion": 2,
                "loungeIdToken": self._token,
                "screenId": self._screen.id,
                "screenIdSecret": self._screen.secret,
                "VER": 8,
                "v": 2,
                "t": 1,
                "zx": uuid.uuid4().hex[:12],
                "RID": self._request,
                **self._session,
                **more,
            }
        )

    def _listen(self) -> None:
        """Until YouTube ends its answer, as it does every few minutes."""
        connection = self._connect(SILENT_SECONDS)
        try:
            connection.connect()
            self._listening = connection
            if self._stopped.is_set() or not self._ready.is_set():
                return
            answer = self._send(connection, self._bind(RID="rpc", CI=0, TYPE="xmlhttp", AID=self._last_heard), None)
            parts = Parts()
            while data := answer.read1(65536):
                for number, name, content in parts.feed(data):
                    if number > self._last_heard:
                        self._last_heard = number
                        self._pass_on(name, content)
        finally:
            self._listening = None
            connection.close()

    def _pass_on(self, name: str, content: dict) -> None:
        if name == "noop":
            return
        log.debug("heard %s", name)
        try:
            self._heard(name, content)
        except (KeyError, ValueError, TypeError, AttributeError) as reason:
            log.warning("%s from YouTube's app was not understood: %r", name, reason)

    def _hang_up(self) -> None:
        connection = self._listening
        if connection and connection.sock:
            try:
                connection.sock.shutdown(2)
            except OSError:
                pass

    def _keep_saying(self) -> None:
        while messages := self._to_say.get():
            if not self._ready.wait(0 if self._stopped.is_set() else ANSWER_SECONDS):
                continue
            form = {"count": len(messages), "ofs": self._said}
            for n, (name, content) in enumerate(messages):
                form[f"req{n}__sc"] = name
                form.update(
                    (f"req{n}_{key}", str(value).lower() if isinstance(value, bool) else value) for key, value in content.items()
                )
            self._said += len(messages)
            log.debug("said %s", ", ".join(name for name, _ in messages))
            try:
                self._ask(self._bind(deviceInfo=json.dumps(DEVICE), AID=self._last_heard), form)
            except (NoAnswer, OSError, HTTPException) as reason:
                log.info("YouTube's app was not told %s: %s", messages[0][0], reason)
                self._ready.clear()
                self._hang_up()  # begins a new session

    def _connect(self, seconds: float) -> HTTPConnection:
        kind = HTTPSConnection if self._youtube.scheme == "https" else HTTPConnection
        return kind(self._youtube.netloc, timeout=seconds)

    def _ask(self, path: str, form: dict | None = None) -> str:
        connection = self._connect(ANSWER_SECONDS)
        try:
            return self._send(connection, path, form).read().decode()
        finally:
            connection.close()

    @staticmethod
    def _send(connection: HTTPConnection, path: str, form: dict | None):
        headers = {"User-Agent": AGENT}
        if form is not None:
            headers["Content-Type"] = "application/x-www-form-urlencoded"
        connection.request(
            "GET" if form is None else "POST", f"/api/lounge/{path}", None if form is None else urlencode(form), headers
        )
        answer = connection.getresponse()
        if answer.status != 200:
            raise NoAnswer(f"{path.split('?')[0]}: {answer.status} {answer.reason}")
        return answer
