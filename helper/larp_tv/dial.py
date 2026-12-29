"""Puts the TV in the list behind the cast icon of YouTube's app, on phones in the same network (the DIAL protocol).

The phone calls out for TVs, reads what this one is, and leaves a code when it is chosen. All the rest goes over YouTube.
"""

import logging
import socket
import threading
import uuid
from collections.abc import Callable
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs
from xml.sax.saxutils import escape

GROUP, SEARCH_PORT = "239.255.255.250", 1900
SERVICE = "urn:dial-multiscreen-org:service:dial:1"
MOST_BYTES = 4096
APP = "/apps/YouTube"

log = logging.getLogger("larp-tv")

DEVICE = """<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0"><specVersion><major>1</major><minor>0</minor></specVersion>
<device><deviceType>urn:schemas-upnp-org:device:tvdevice:1</deviceType><friendlyName>{name}</friendlyName>
<manufacturer>larp-tv</manufacturer><modelName>larp-tv</modelName><UDN>uuid:{id}</UDN></device></root>
"""
STATE = """<?xml version="1.0" encoding="UTF-8"?>
<service xmlns="urn:dial-multiscreen-org:schemas:dial" dialVer="1.7"><name>YouTube</name>
<options allowStop="false"/><state>{state}</state>{running}</service>
"""
# The app asks for this all the time while it is linked, and unlinks when it hears that YouTube has stopped.
RUNNING = '<link rel="run" href="run"/><additionalData><screenId>{screen}</screenId></additionalData>'


def state(screen: str) -> str:
    """SCREEN is YouTube's id of the TV while a phone uses it, else nothing."""
    return STATE.format(state="running" if screen else "stopped", running=RUNNING.format(screen=escape(screen)) if screen else "")


def is_trusted(origin: str | None) -> bool:
    """Not any web page the user has open: apps, and YouTube's own site."""
    return not origin or origin.startswith("package:") or origin == "https://www.youtube.com"


class Dial:
    """In the list from start() to stop(). CHOSEN gets the code of a phone that chose this TV. IN_USE gives what state() takes."""

    def __init__(
        self, name: str, port: int, chosen: Callable[[str], None], in_use: Callable[[], str], search_port: int = SEARCH_PORT
    ):
        self._id = str(uuid.uuid5(uuid.NAMESPACE_DNS, f"{socket.gethostname()}.{name}"))
        self._server = ThreadingHTTPServer(("", port), self._handler(name, chosen, in_use))
        self._server.daemon_threads = True
        self.port = self._server.server_port
        self._searches = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._searches.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._searches.bind(("", search_port))
        self._searches.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(GROUP) + bytes(4))
        self.search_port = self._searches.getsockname()[1]

    def start(self) -> None:
        threading.Thread(target=self._server.serve_forever, daemon=True).start()
        threading.Thread(target=self._answer_searches, daemon=True).start()

    def stop(self) -> None:
        self._server.shutdown()
        self._server.server_close()
        try:
            self._searches.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass  # nobody is connected to it, but the wait for a search ends
        self._searches.close()

    def _answer_searches(self) -> None:
        while True:
            try:
                search, phone = self._searches.recvfrom(MOST_BYTES)
            except OSError:
                return
            if search.startswith(b"M-SEARCH") and SERVICE.encode() in search:
                self._answer(phone)

    def _answer(self, phone: tuple[str, int]) -> None:
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as way:
                way.connect(phone)
                lines = (
                    "HTTP/1.1 200 OK",
                    f"LOCATION: http://{way.getsockname()[0]}:{self.port}/tv.xml",
                    "CACHE-CONTROL: max-age=1800",
                    "EXT:",
                    "SERVER: Linux/1 UPnP/1.1 larp-tv/1",
                    f"ST: {SERVICE}",
                    f"USN: uuid:{self._id}::{SERVICE}",
                )
                self._searches.sendto("\r\n".join([*lines, "", ""]).encode(), phone)
        except OSError as reason:
            log.info("a phone that looks for TVs got no answer: %s", reason)

    def _handler(self, name: str, chosen: Callable[[str], None], in_use: Callable[[], str]) -> type[BaseHTTPRequestHandler]:
        device = DEVICE.format(name=escape(name), id=self._id)

        class Handler(BaseHTTPRequestHandler):
            timeout = 10

            def do_GET(self):
                here = f"http://{self.connection.getsockname()[0]}:{self.server.server_port}"
                if self.path == "/tv.xml":
                    self._reply(200, device, ("Application-URL", f"{here}/apps/"))
                elif self.path.split("?")[0] == APP and is_trusted(self.headers["Origin"]):
                    screen = in_use()
                    log.debug("the app asks for the state: %s", "running" if screen else "stopped")
                    self._reply(200, state(screen))
                else:
                    self._reply(404)

            def do_POST(self):
                size = int(self.headers["Content-Length"] or 0)
                if self.path.split("?")[0] != APP or not is_trusted(self.headers["Origin"]) or not 0 < size <= MOST_BYTES:
                    return self._reply(404)
                asked = parse_qs(self.rfile.read(size).decode(errors="replace"))
                code, theme = asked.get("pairingCode", [""])[0], asked.get("theme", ["cl"])[0]
                if not code or theme != "cl":  # YouTube Music has a list of its own
                    return self._reply(503)
                log.debug("a phone chose the TV")
                threading.Thread(target=chosen, args=(code,), daemon=True).start()
                here = f"http://{self.connection.getsockname()[0]}:{self.server.server_port}"
                self._reply(201, "", ("Location", f"{here}{APP}/run"))

            def _reply(self, status, content="", *headers):
                self.send_response(status)
                for key, value in (
                    ("Content-Type", 'text/xml; charset="utf-8"'),
                    ("Content-Length", str(len(content.encode()))),
                    *headers,
                ):
                    self.send_header(key, value)
                self.end_headers()
                self.wfile.write(content.encode())

            def log_message(self, *_):
                pass

        return Handler
