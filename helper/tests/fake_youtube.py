import json
import queue
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit


class Lounges:
    """The part of YouTube that TVs and phones meet in."""

    def __init__(self):
        self.said, self.registered, self.made, self.sessions = [], [], 0, 0
        self.to_tv = queue.Queue()
        self.refuses_once = threading.Event()
        lounges = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                path, asked = self._asked()
                if path == "pairing/generate_screen_id":
                    lounges.made += 1
                    return self._reply(json.dumps({"screenId": f"screen{lounges.made}", "screenIdSecret": "s3cret"}))
                assert path == "bc/bind" and asked["SID"] == f"sid{lounges.sessions}" and asked["screenIdSecret"] == "s3cret"
                self.send_response(200)
                self.end_headers()
                last, session = int(asked["AID"]), lounges.sessions
                while (message := lounges.to_tv.get()) is not None:
                    if session != lounges.sessions:
                        return lounges.to_tv.put(message)  # it is for the session after this one
                    last += 1
                    self.wfile.write(framed([[last, message]]))

            def do_POST(self):
                form = {k: v[0] for k, v in parse_qs(self.rfile.read(int(self.headers["Content-Length"])).decode()).items()}
                path, asked = self._asked()
                if path == "pairing/get_lounge_token_batch":
                    known = form["screen_ids"] == f"screen{lounges.made}"
                    return self._reply(json.dumps({"screens": [{"loungeToken": "token"}]} if known else {}))
                if path == "pairing/get_pairing_code":
                    assert form["lounge_token"] == "token" and form["screenIdSecret"] == "s3cret"
                    return self._reply("123456789012")
                if path == "pairing/register_pairing_code":
                    lounges.registered.append((form["pairing_code"], form["screen_id"]))
                    return self._reply("")
                if "SID" not in asked:
                    lounges.sessions += 1
                    first = [
                        [0, ["c", f"sid{lounges.sessions}", "", 8]],
                        [1, ["S", "g"]],
                        [2, ["loungeStatus", {"devices": "[]"}]],
                    ]
                    return self._reply(framed(first).decode())
                if lounges.refuses_once.is_set():
                    lounges.refuses_once.clear()
                    lounges.to_tv.put(None)
                    return self.send_error(400, "Unknown SID")
                for n in range(int(form["count"])):
                    lounges.said.append((form[f"req{n}__sc"], int(form["ofs"]) + n, form))
                return self._reply("")

            def _asked(self):
                parts = urlsplit(self.path)
                return parts.path.removeprefix("/api/lounge/"), {k: v[0] for k, v in parse_qs(parts.query).items()}

            def _reply(self, text):
                self.send_response(200)
                self.send_header("Content-Length", str(len(text.encode())))
                self.end_headers()
                self.wfile.write(text.encode())

            def log_message(self, *_):
                pass

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.daemon_threads = True
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.address = f"http://127.0.0.1:{self.server.server_port}"

    def names(self):
        return [name for name, *_ in self.said]


def framed(messages):
    text = json.dumps(messages, ensure_ascii=False)
    return f"{len(text)}\n{text}\n".encode()
