"""Text lines over TCP to a port of the runner's server at 127.0.0.1, beside a multiplayer run:
the scenario keys `server_socket` (port) and `server_socket_line` of [probe]."""
from __future__ import annotations

import fnmatch
import json
import socket
import threading
import time
from pathlib import Path
from typing import Any

HOST = "127.0.0.1"
MAX_LINES = 32
REPEAT_SECONDS = 1.0
QUIET_SECONDS = 1.0
LINE_TIMEOUT_SECONDS = 150.0


def parse_socket_line(spec: str) -> tuple[str, str]:
    """`<line>` or `<line> -> <pattern>`: the text to send and the answer line to wait for."""
    text, _, pattern = spec.partition("->")
    if not text.strip():
        raise ValueError(f"server_socket_line needs '<line>' or '<line> -> <pattern>': {spec!r}")
    return text.strip(), pattern.strip()


class ServerSocket:
    """Sends the lines one after the other. A line with a pattern is sent once per second until a
    line of the answer matches it; a line without one is sent once, its answer ends after a second
    without data. Every answer line is the event `answer` of the log, kind = the first word sent."""

    def __init__(self, port: int, lines: list[str], log_path: Path):
        if not 1 <= port <= 65535:
            raise ValueError(f"server_socket must be a port, 1..65535: {port}")
        if not 1 <= len(lines) <= MAX_LINES:
            raise ValueError(f"server_socket needs 1..{MAX_LINES} server_socket_line entries: {len(lines)}")
        self.port = port
        self.lines = [parse_socket_line(line) for line in lines]
        self.log_path = log_path
        self.events: list[dict[str, Any]] = []
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.started_at = 0.0

    def start(self) -> None:
        self.started_at = time.monotonic()
        self.thread.start()

    def _log(self, event: str, **fields: Any) -> None:
        self.events.append({"event": event, "t_ms": round((time.monotonic() - self.started_at) * 1000), **fields})

    def _run(self) -> None:
        try:
            with socket.create_connection((HOST, self.port), timeout=10) as conn:
                conn.settimeout(0.1)
                self._log("connected", port=self.port)
                for text, pattern in self.lines:
                    if not self._exchange(conn, text, pattern):
                        return
                self._log("finished", lines=len(self.lines))
        except OSError as error:
            self._log("error", detail=str(error))

    def _exchange(self, conn: socket.socket, text: str, pattern: str) -> bool:
        kind = text.split()[0].lower()
        end = time.monotonic() + LINE_TIMEOUT_SECONDS
        while not self.stop_event.is_set() and time.monotonic() < end:
            conn.sendall((text + "\r\n").encode("latin1"))
            answer, closed = self._read(conn, REPEAT_SECONDS if pattern else QUIET_SECONDS)
            found = not pattern or any(fnmatch.fnmatch(line.lower(), pattern.lower()) for line in answer)
            if found:
                for line in answer:
                    self._log("answer", kind=kind, text=line)
            if closed:
                self._log("closed", kind=kind)
                return False
            if found:
                return True
        self._log("no_answer", kind=kind, pattern=pattern)
        return False

    def _read(self, conn: socket.socket, quiet: float) -> tuple[list[str], bool]:
        data = b""
        last = time.monotonic()
        closed = False
        while time.monotonic() - last < quiet and not self.stop_event.is_set():
            try:
                part = conn.recv(65536)
            except TimeoutError:
                continue
            if not part:
                closed = True
                break
            data += part
            last = time.monotonic()
        return [line for line in data.decode("latin1").splitlines() if line.strip()], closed

    def finish(self) -> None:
        self.stop_event.set()
        if self.thread.is_alive():
            self.thread.join(timeout=15)
        self.log_path.write_text("".join(json.dumps(ev) + "\n" for ev in self.events), encoding="utf-8")
