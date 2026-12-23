"""Unit tests for the runner's lines to a port of the server (server_socket)."""

from __future__ import annotations

import socket
import tempfile
import threading
import unittest
from pathlib import Path

from tools.harnesses.fl_probe import runner, server_socket


class ServerSocketTest(unittest.TestCase):
    def run_lines(self, lines: list[str], answers: dict[str, list[str]]) -> list[dict]:
        listener = socket.create_server((server_socket.HOST, 0))

        def serve():
            conn, _ = listener.accept()
            with conn, conn.makefile("rwb", buffering=0) as stream:
                for raw in stream:
                    texts = answers[raw.decode().strip()]
                    stream.write((texts.pop(0) if len(texts) > 1 else texts[0]).encode())

        threading.Thread(target=serve, daemon=True).start()
        with tempfile.TemporaryDirectory() as tmp:
            client = server_socket.ServerSocket(listener.getsockname()[1], lines, Path(tmp) / "s.jsonl")
            client.start()
            client.thread.join(timeout=20)
            client.finish()
        listener.close()
        return client.events

    def test_a_line_is_repeated_until_its_answer_matches(self):
        events = self.run_lines(["list -> name=*", "end"], {"list": ["OK\n", "name=a\nOK\n"], "end": ["bye\n"]})
        self.assertEqual([(ev["kind"], ev["text"]) for ev in events if ev["event"] == "answer"],
                         [("list", "name=a"), ("list", "OK"), ("end", "bye")])
        self.assertEqual(events[-1]["event"], "finished")

    def test_lines_and_account_files_are_checked(self):
        self.assertEqual(server_socket.parse_socket_line("pass x -> OK"), ("pass x", "OK"))
        for bad in ("", " -> OK"):
            with self.assertRaises(ValueError):
                server_socket.parse_socket_line(bad)
        for bad in ("a.ini", "a.ini -> ../b.ini", "a.ini -> b.exe"):
            with self.assertRaises(ValueError):
                runner.resolve_account_files(Path(__file__), [bad])


if __name__ == "__main__":
    unittest.main()
