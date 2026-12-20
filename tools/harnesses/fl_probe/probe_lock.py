"""Locks that keep two probe runs apart.

Two runs at once break each other: they share the staging folder of a working copy, and every run
shares the owner's Freelancer user folder (saves, `PerfOptions.ini`, `FLSpew.txt`) and the server
port of this machine. A run therefore holds two locks while it builds, stages and runs the game:

- the tree lock (`tools/harnesses/.staging/.probe.lock`), for the staging folder and the probe
  build of one working copy;
- the machine lock (`%LOCALAPPDATA%/fl_probe/machine.lock`), for what all working copies of this
  machine share.

A lock is an operating-system byte-range lock on its file (`msvcrt.locking`). The system releases
it when the process ends, also when it is killed, so a lock is never held by a dead process. The
holder writes who it is into `<lock>.owner` and removes that file when it releases the lock; a
taker that finds the file left behind knows that the holder ended without releasing, says so and
hands the file's game processes to `on_takeover`. A waiter leaves `<lock>.wait.<pid>` while it
waits, so a holder that releases and wants the lock again for its next run steps back once."""

from __future__ import annotations

import ctypes
import json
import msvcrt
import os
import sys
import time
from pathlib import Path
from typing import Any, Callable, TextIO

DEFAULT_WAIT_SECONDS = 30 * 60.0
POLL_SECONDS = 0.25
# A holder that wants the lock again right after releasing it waits this long when another
# process waits, longer than a waiter's poll.
YIELD_SECONDS = 1.0

_PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
_PROCESS_TERMINATE = 0x0001
_SYNCHRONIZE = 0x00100000
_STILL_ACTIVE = 259
_ERROR_ACCESS_DENIED = 5

_kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
_kernel32.OpenProcess.argtypes = [ctypes.c_ulong, ctypes.c_bool, ctypes.c_ulong]
_kernel32.OpenProcess.restype = ctypes.c_void_p
_kernel32.CloseHandle.argtypes = [ctypes.c_void_p]
_kernel32.GetExitCodeProcess.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong)]
_kernel32.QueryFullProcessImageNameW.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_wchar_p,
                                                 ctypes.POINTER(ctypes.c_ulong)]
_kernel32.TerminateProcess.argtypes = [ctypes.c_void_p, ctypes.c_uint]
_kernel32.WaitForSingleObject.argtypes = [ctypes.c_void_p, ctypes.c_ulong]


class ProbeLockTimeout(Exception):
    """The lock stayed taken for the whole wait. Not a RuntimeError: a pass stops at it instead of
    trying every further scenario."""


def process_alive(pid: int) -> bool:
    """Whether a process with this id runs."""
    if pid <= 0:
        return False
    handle = _kernel32.OpenProcess(_PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not handle:
        # Access denied still means the process exists.
        return ctypes.get_last_error() == _ERROR_ACCESS_DENIED
    try:
        code = ctypes.c_ulong()
        if not _kernel32.GetExitCodeProcess(handle, ctypes.byref(code)):
            return True
        return code.value == _STILL_ACTIVE
    finally:
        _kernel32.CloseHandle(handle)


def process_image(pid: int) -> str | None:
    """The full path of a process's executable, or None."""
    handle = _kernel32.OpenProcess(_PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not handle:
        return None
    try:
        size = ctypes.c_ulong(1024)
        buffer = ctypes.create_unicode_buffer(size.value)
        if not _kernel32.QueryFullProcessImageNameW(handle, 0, buffer, ctypes.byref(size)):
            return None
        return buffer.value
    finally:
        _kernel32.CloseHandle(handle)


def read_owner(path: Path) -> dict[str, Any] | None:
    """The holder record of a lock file (`<lock>.owner`), or None."""
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def describe_owner(owner: dict[str, Any] | None) -> str:
    if not owner:
        return "holder unknown"
    since = time.strftime("%H:%M:%S", time.localtime(owner.get("since", 0)))
    text = f"pid {owner.get('pid')} since {since}"
    if owner.get("what"):
        text += f", {owner['what']}"
    if owner.get("tree"):
        text += f", {owner['tree']}"
    return text


class ProbeLock:
    """One lock file. `acquire` waits up to `wait_seconds`; `release` frees it. Re-entrant within a
    process: a nested acquire only counts."""

    def __init__(self, path: Path, title: str, tree: str = "",
                 on_takeover: Callable[[dict[str, Any]], None] | None = None,
                 out: TextIO | None = None):
        self.path = path
        self.title = title
        self.tree = tree
        self.on_takeover = on_takeover
        self.out = out
        self.owner_path = path.with_name(path.name + ".owner")
        self.wait_path = path.with_name(f"{path.name}.wait.{os.getpid()}")
        self._file: Any = None
        self._depth = 0
        self._released_at: float | None = None
        self.waited_s = 0.0

    @property
    def held(self) -> bool:
        return self._depth > 0

    def _try_lock(self) -> bool:
        self.path.parent.mkdir(parents=True, exist_ok=True)
        handle = open(self.path, "a+b")
        try:
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            handle.close()
            return False
        self._file = handle
        return True

    def _others_waiting(self) -> bool:
        for marker in self.path.parent.glob(self.path.name + ".wait.*"):
            try:
                pid = int(marker.name.rsplit(".", 1)[1])
            except ValueError:
                continue
            if pid == os.getpid():
                continue
            if process_alive(pid):
                return True
            marker.unlink(missing_ok=True)
        return False

    def acquire(self, what: str, wait_seconds: float = DEFAULT_WAIT_SECONDS) -> float:
        """Takes the lock for `what` (shown to other waiters); returns the seconds waited."""
        if self._depth:
            self._depth += 1
            return 0.0
        t0 = time.monotonic()
        # Step back once after an own release when another process waits.
        if self._released_at is not None and self._others_waiting():
            time.sleep(max(0.0, YIELD_SECONDS - (time.monotonic() - self._released_at)))
        announced = False
        try:
            while not self._try_lock():
                if not announced:
                    self.wait_path.parent.mkdir(parents=True, exist_ok=True)
                    self.wait_path.write_text(what, encoding="utf-8")
                    owner = read_owner(self.owner_path)
                    print(f"waiting for the {self.title} ({describe_owner(owner)}); up to "
                          f"{wait_seconds / 60:.0f} min", file=self.out or sys.stderr, flush=True)
                    announced = True
                if time.monotonic() - t0 >= wait_seconds:
                    owner = read_owner(self.owner_path)
                    raise ProbeLockTimeout(
                        f"The {self.title} stayed taken for {wait_seconds / 60:.1f} min "
                        f"({describe_owner(owner)}); nothing was staged or started. Wait for that "
                        f"run, or wait longer with --lock-wait <minutes>. Lock file: {self.path}")
                time.sleep(POLL_SECONDS)
        finally:
            if announced:
                self.wait_path.unlink(missing_ok=True)
        self._depth = 1
        self.waited_s = time.monotonic() - t0
        left = read_owner(self.owner_path)
        if left is not None:
            print(f"the {self.title} was left by a run that ended without releasing it "
                  f"({describe_owner(left)}); taken over", file=self.out or sys.stderr, flush=True)
            if self.on_takeover is not None:
                self.on_takeover(left)
        self._write_owner({"pid": os.getpid(), "since": time.time(), "what": what,
                           "tree": self.tree, "children": []})
        return self.waited_s

    def _write_owner(self, record: dict[str, Any]) -> None:
        tmp = self.owner_path.with_name(self.owner_path.name + f".{os.getpid()}.tmp")
        tmp.write_text(json.dumps(record), encoding="utf-8")
        os.replace(tmp, self.owner_path)

    def add_child(self, pid: int) -> None:
        """Records a game process of the holder's run, for a taker after a crash of the holder."""
        if not self._depth:
            return
        record = read_owner(self.owner_path) or {"pid": os.getpid(), "since": time.time()}
        image = process_image(pid)
        record.setdefault("children", []).append({"pid": pid, "image": image})
        self._write_owner(record)

    def release(self) -> None:
        if not self._depth:
            return
        self._depth -= 1
        if self._depth:
            return
        self.owner_path.unlink(missing_ok=True)
        try:
            self._file.seek(0)
            msvcrt.locking(self._file.fileno(), msvcrt.LK_UNLCK, 1)
        except OSError:
            pass
        self._file.close()
        self._file = None
        self._released_at = time.monotonic()


def end_left_children(owner: dict[str, Any], out: TextIO | None = None) -> list[int]:
    """Ends the game processes a holder that ended without releasing its lock left running: the
    recorded children that still run the same executable. Returns their ids."""
    ended: list[int] = []
    for child in owner.get("children") or []:
        pid = int(child.get("pid") or 0)
        image = child.get("image")
        if not pid or not image or not process_alive(pid):
            continue
        if (process_image(pid) or "").lower() != image.lower():
            continue
        handle = _kernel32.OpenProcess(_PROCESS_TERMINATE | _SYNCHRONIZE, False, pid)
        if not handle:
            continue
        try:
            _kernel32.TerminateProcess(handle, 1)
            _kernel32.WaitForSingleObject(handle, 10000)
        finally:
            _kernel32.CloseHandle(handle)
        ended.append(pid)
        print(f"ended {Path(image).name} {pid}, left running by that run", file=out or sys.stderr,
              flush=True)
    return ended
