"""Mutes the Windows audio sessions of one game process ([probe] mute = true).

The game is not changed: the runner sets the mute flag of the process's sessions in the Windows
volume mixer (Core Audio, ISimpleAudioVolume::SetMute), as a user would in the mixer. A session
appears only when the process first opens an audio device, so a thread looks for new sessions
until the run ends. Windows keeps the mixer setting of an executable path; the staged
freelancer.exe can therefore stay muted in later runs of the same working copy.
"""

from __future__ import annotations

import ctypes
import ctypes.wintypes as wt
import sys
import threading

POLL_SECONDS = 0.1

_CLSID_DEVICE_ENUMERATOR = "BCDE0395-E52F-467C-8E3D-C4579291692E"
_IID_DEVICE_ENUMERATOR = "A95664D2-9614-4F35-A746-DE8DB63617E6"
_IID_SESSION_MANAGER2 = "77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"
_IID_SESSION_CONTROL2 = "BFB7FF88-7239-4FC9-8FA2-07C950BE9C6D"
_IID_SIMPLE_VOLUME = "87CE5498-68D6-44E5-9215-6DA47EF883D8"

_CLSCTX_ALL = 23
_E_RENDER = 0   # EDataFlow eRender
_E_MULTIMEDIA = 1  # ERole eMultimedia

# Vtable slots after IUnknown's three.
_SLOT_RELEASE = 2
_SLOT_ENUMERATOR_GET_DEFAULT_ENDPOINT = 4
_SLOT_DEVICE_ACTIVATE = 3
_SLOT_MANAGER2_GET_SESSION_ENUMERATOR = 5
_SLOT_SESSIONS_GET_COUNT = 3
_SLOT_SESSIONS_GET_SESSION = 4
_SLOT_CONTROL2_GET_PROCESS_ID = 14
_SLOT_VOLUME_SET_MUTE = 5


class _Guid(ctypes.Structure):
    _fields_ = [("d1", ctypes.c_uint32), ("d2", ctypes.c_uint16), ("d3", ctypes.c_uint16),
                ("d4", ctypes.c_ubyte * 8)]


def _call(obj: ctypes.c_void_p, slot: int, *args: tuple[type, object]) -> int:
    """Calls the COM method at `slot`; each argument is (ctypes type, value). Returns the HRESULT."""
    vtable = ctypes.cast(ctypes.cast(obj, ctypes.POINTER(ctypes.c_void_p))[0],
                         ctypes.POINTER(ctypes.c_void_p))
    prototype = ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, *[kind for kind, _ in args])
    return prototype(vtable[slot])(obj, *[value for _, value in args])


def _release(obj: ctypes.c_void_p) -> None:
    if obj:
        vtable = ctypes.cast(ctypes.cast(obj, ctypes.POINTER(ctypes.c_void_p))[0],
                             ctypes.POINTER(ctypes.c_void_p))
        ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(vtable[_SLOT_RELEASE])(obj)


class _Sessions:
    """The session list of the default output device, opened for one pass."""

    def __init__(self, ole32: ctypes.OleDLL) -> None:
        self._ole32 = ole32
        self._held: list[ctypes.c_void_p] = []

    def _guid(self, text: str) -> _Guid:
        value = _Guid()
        self._ole32.CLSIDFromString(ctypes.c_wchar_p("{" + text + "}"), ctypes.byref(value))
        return value

    def _keep(self, obj: ctypes.c_void_p) -> ctypes.c_void_p:
        self._held.append(obj)
        return obj

    def close(self) -> None:
        for obj in reversed(self._held):
            _release(obj)
        self._held.clear()

    def mute(self, pid: int) -> int:
        """Sets the mute flag of every session of process `pid`; returns how many it found."""
        pointer = ctypes.c_void_p
        enumerator = pointer()
        clsid = self._guid(_CLSID_DEVICE_ENUMERATOR)
        iid = self._guid(_IID_DEVICE_ENUMERATOR)
        try:
            self._ole32.CoCreateInstance(ctypes.byref(clsid), None, 1, ctypes.byref(iid),
                                         ctypes.byref(enumerator))
        except OSError:
            return 0
        self._keep(enumerator)
        device = pointer()
        if _call(enumerator, _SLOT_ENUMERATOR_GET_DEFAULT_ENDPOINT, (ctypes.c_int, _E_RENDER),
                 (ctypes.c_int, _E_MULTIMEDIA), (pointer, ctypes.byref(device))) != 0:
            return 0
        self._keep(device)
        manager = pointer()
        manager_iid = self._guid(_IID_SESSION_MANAGER2)
        if _call(device, _SLOT_DEVICE_ACTIVATE, (pointer, ctypes.byref(manager_iid)),
                 (ctypes.c_uint, _CLSCTX_ALL), (pointer, None),
                 (pointer, ctypes.byref(manager))) != 0:
            return 0
        self._keep(manager)
        sessions = pointer()
        if _call(manager, _SLOT_MANAGER2_GET_SESSION_ENUMERATOR,
                 (pointer, ctypes.byref(sessions))) != 0:
            return 0
        self._keep(sessions)
        count = ctypes.c_int()
        if _call(sessions, _SLOT_SESSIONS_GET_COUNT, (pointer, ctypes.byref(count))) != 0:
            return 0
        control_iid = self._guid(_IID_SESSION_CONTROL2)
        volume_iid = self._guid(_IID_SIMPLE_VOLUME)
        found = 0
        for index in range(count.value):
            control = pointer()
            if _call(sessions, _SLOT_SESSIONS_GET_SESSION, (ctypes.c_int, index),
                     (pointer, ctypes.byref(control))) != 0:
                continue
            control2 = pointer()
            if _call(control, 0, (pointer, ctypes.byref(control_iid)),
                     (pointer, ctypes.byref(control2))) == 0:
                session_pid = wt.DWORD()
                _call(control2, _SLOT_CONTROL2_GET_PROCESS_ID, (pointer, ctypes.byref(session_pid)))
                if session_pid.value == pid:
                    volume = pointer()
                    if _call(control2, 0, (pointer, ctypes.byref(volume_iid)),
                             (pointer, ctypes.byref(volume))) == 0:
                        if _call(volume, _SLOT_VOLUME_SET_MUTE, (ctypes.c_int, 1),
                                 (pointer, None)) == 0:
                            found += 1
                        _release(volume)
                _release(control2)
            _release(control)
        return found


class GameMuter:
    """Keeps the audio sessions of process `pid` muted from start() to stop()."""

    def __init__(self, pid: int) -> None:
        self.pid = pid
        self.sessions_muted = 0
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None

    def start(self) -> None:
        if sys.platform != "win32":
            return
        self._thread = threading.Thread(target=self._run, name="fl_probe mute", daemon=True)
        self._thread.start()

    def stop(self) -> int:
        """Ends the thread; returns the largest number of sessions muted in one pass."""
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=5)
        return self.sessions_muted

    def _run(self) -> None:
        ole32 = ctypes.OleDLL("ole32")
        try:
            ole32.CoInitializeEx(None, 0)
        except OSError:
            return
        try:
            while not self._stop.is_set():
                sessions = _Sessions(ole32)
                try:
                    found = sessions.mute(self.pid)
                finally:
                    sessions.close()
                self.sessions_muted = max(self.sessions_muted, found)
                self._stop.wait(POLL_SECONDS)
        finally:
            ole32.CoUninitialize()
