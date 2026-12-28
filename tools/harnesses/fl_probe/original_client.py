"""The original game's client in a run (`original_client`): the copy of freelancer.exe that loads
the probe before anything else, and its start with the low integrity level of Windows.

Windows refuses a process of the low integrity level every write to files, folders and registry
keys of the user that are not marked for this level. The runner marks only the folders of the run
(mark_low_integrity). So the original client cannot change the user's saves, settings or account,
whatever it calls and whether the probe replaces the call or not."""

from __future__ import annotations

import ctypes
import os
import struct
import subprocess
from ctypes import wintypes
from pathlib import Path

PROBE_IMPORT = ("fl_probe.dll", "FlProbeImport")
SECTION_NAME = b".probe\0\0"
SECTION_READ_WRITE_DATA = 0xC0000040
SECTION_WRITABLE = 0x80000000
IMPORT_DIRECTORY = 1
IMPORT_ADDRESS_DIRECTORY = 12
DESCRIPTOR_SIZE = 20


def _align(value: int, step: int) -> int:
    return (value + step - 1) // step * step


def with_first_import(exe: bytes, dll: str, function: str) -> bytes:
    """A 32-bit program whose import table names `dll` before all others. Windows starts the DLLs
    of a program in the order of this table, each after the DLLs that it needs itself."""
    out = bytearray(exe)
    pe = struct.unpack_from("<I", out, 0x3C)[0]
    if out[:2] != b"MZ" or out[pe:pe + 4] != b"PE\0\0" or struct.unpack_from("<H", out, pe + 24)[0] != 0x10B:
        raise ValueError("not a 32-bit program")
    count, optional_size = struct.unpack_from("<H", out, pe + 6)[0], struct.unpack_from("<H", out, pe + 20)[0]
    optional = pe + 24
    section_align, file_align = struct.unpack_from("<II", out, optional + 32)
    headers_size = struct.unpack_from("<I", out, optional + 60)[0]
    directories = optional + 96
    table = optional + optional_size
    sections = [struct.unpack_from("<8sIIII12xI", out, table + 40 * i) for i in range(count)]
    if table + 40 * (count + 1) > headers_size or any(out[table + 40 * count:table + 40 * (count + 1)]):
        raise ValueError("no room for another section header")

    def file_offset(rva: int) -> int:
        for _, virtual_size, start, raw_size, raw, _ in sections:
            if start <= rva < start + max(virtual_size, raw_size):
                return rva - start + raw
        raise ValueError(f"address 0x{rva:x} lies in no section")

    descriptors = b""
    at = file_offset(struct.unpack_from("<I", out, directories + 8 * IMPORT_DIRECTORY)[0])
    while struct.unpack_from("<I", out, at + 12)[0] != 0:
        descriptors += bytes(out[at:at + DESCRIPTOR_SIZE])
        at += DESCRIPTOR_SIZE

    start = _align(max(s[2] + max(s[1], s[3]) for s in sections), section_align)
    names_table = DESCRIPTOR_SIZE + len(descriptors) + DESCRIPTOR_SIZE
    address_table = names_table + 8
    dll_name = address_table + 8
    by_name = _align(dll_name + len(dll) + 1, 2)
    body = struct.pack("<IIIII", start + names_table, 0, 0, start + dll_name, start + address_table)
    body += descriptors + bytes(DESCRIPTOR_SIZE)
    body += struct.pack("<IIII", start + by_name, 0, start + by_name, 0)
    body += dll.encode("ascii").ljust(by_name - dll_name, b"\0")
    body += struct.pack("<H", 0) + function.encode("ascii") + b"\0"

    raw = _align(len(out), file_align)
    raw_size = _align(len(body), file_align)
    out += bytes(raw - len(out)) + body.ljust(raw_size, b"\0")
    # Windows writes the addresses of the functions into the program's own tables; without an entry
    # for them in the directory it relies on the sections being writable.
    for i, section in enumerate(sections):
        if section[5] & SECTION_READ_WRITE_DATA & ~SECTION_WRITABLE:
            struct.pack_into("<I", out, table + 40 * i + 36, section[5] | SECTION_WRITABLE)
    struct.pack_into("<8sIIII12xI", out, table + 40 * count, SECTION_NAME, len(body), start, raw_size, raw,
                     SECTION_READ_WRITE_DATA)
    struct.pack_into("<H", out, pe + 6, count + 1)
    struct.pack_into("<I", out, optional + 56, _align(start + len(body), section_align))
    struct.pack_into("<II", out, directories + 8 * IMPORT_DIRECTORY, start, names_table)
    struct.pack_into("<II", out, directories + 8 * IMPORT_ADDRESS_DIRECTORY, 0, 0)
    return bytes(out)


def _icacls(folder: Path, *args: str) -> str:
    """Runs icacls on a folder; the error text, empty on success."""
    res = subprocess.run(["icacls", str(folder), *args], capture_output=True, text=True, errors="replace",
                         check=False)
    return "" if res.returncode == 0 else f"{res.stdout}{res.stderr}"


def mark_low_integrity(folder: Path) -> None:
    """Lets processes of the low integrity level write to this folder and to what is made in it. Only
    for folders that the run makes itself: the label needs full access, which the folder's owner gets
    here when the drive gives its users less."""
    label = ("/setintegritylevel", "(OI)(CI)L")
    if not _icacls(folder, *label):
        return
    user = f"{os.environ.get('USERDOMAIN', '.')}\\{os.environ.get('USERNAME', '')}"
    error = _icacls(folder, "/grant", f"{user}:(OI)(CI)F") or _icacls(folder, *label)
    if error:
        raise RuntimeError(f"icacls could not mark {folder}: {error}")


class _StartupInfo(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR),
                ("lpTitle", wintypes.LPWSTR), ("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD),
                ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD), ("dwXCountChars", wintypes.DWORD),
                ("dwYCountChars", wintypes.DWORD), ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
                ("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
                ("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE)]


class _ProcessInformation(ctypes.Structure):
    _fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE), ("dwProcessId", wintypes.DWORD),
                ("dwThreadId", wintypes.DWORD)]


class _SidAndAttributes(ctypes.Structure):
    _fields_ = [("Sid", ctypes.c_void_p), ("Attributes", wintypes.DWORD)]


TOKEN_ACCESS = 0x0001 | 0x0002 | 0x0008 | 0x0080  # assign primary, duplicate, query, adjust default
TOKEN_PRIMARY = 1
SECURITY_ANONYMOUS = 0
TOKEN_INTEGRITY_LEVEL = 25
SE_GROUP_INTEGRITY = 0x20
LOW_INTEGRITY_SID = "S-1-16-4096"
CREATE_SUSPENDED = 0x4
CREATE_UNICODE_ENVIRONMENT = 0x400
STARTF_USESHOWWINDOW = 1
WAIT_TIMEOUT = 0x102
INFINITE = 0xFFFFFFFF


def _declare() -> tuple[ctypes.WinDLL, ctypes.WinDLL]:
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    advapi32 = ctypes.WinDLL("advapi32", use_last_error=True)
    kernel32.GetCurrentProcess.restype = wintypes.HANDLE
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel32.LocalFree.argtypes = [ctypes.c_void_p]
    kernel32.ResumeThread.argtypes = [wintypes.HANDLE]
    kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel32.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
    kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    advapi32.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
    advapi32.DuplicateTokenEx.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p, ctypes.c_int,
                                          ctypes.c_int, ctypes.POINTER(wintypes.HANDLE)]
    advapi32.ConvertStringSidToSidW.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(ctypes.c_void_p)]
    advapi32.SetTokenInformation.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    advapi32.GetTokenInformation.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD,
                                             ctypes.POINTER(wintypes.DWORD)]
    advapi32.EqualSid.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    advapi32.CreateProcessAsUserW.argtypes = [
        wintypes.HANDLE, wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL,
        wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR, ctypes.POINTER(_StartupInfo),
        ctypes.POINTER(_ProcessInformation)]
    return kernel32, advapi32


def _check(ok: int, what: str) -> None:
    if not ok:
        raise OSError(ctypes.get_last_error(), f"{what}: {ctypes.FormatError(ctypes.get_last_error())}")


class LowIntegrityProcess:
    """A process of the low integrity level, with the members of subprocess.Popen that the runner uses.
    It starts suspended and runs only after its integrity level has been read back."""

    def __init__(self, args: list[str], cwd: str, env: dict[str, str], show: int):
        self._kernel32, self._advapi32 = _declare()
        self.args = args
        self.returncode: int | None = None
        own, token, sid = wintypes.HANDLE(), wintypes.HANDLE(), ctypes.c_void_p()
        info = _ProcessInformation()
        try:
            _check(self._advapi32.OpenProcessToken(self._kernel32.GetCurrentProcess(), TOKEN_ACCESS,
                                                   ctypes.byref(own)), "OpenProcessToken")
            _check(self._advapi32.DuplicateTokenEx(own, TOKEN_ACCESS, None, SECURITY_ANONYMOUS, TOKEN_PRIMARY,
                                                   ctypes.byref(token)), "DuplicateTokenEx")
            _check(self._advapi32.ConvertStringSidToSidW(LOW_INTEGRITY_SID, ctypes.byref(sid)), "low integrity SID")
            label = _SidAndAttributes(sid, SE_GROUP_INTEGRITY)
            _check(self._advapi32.SetTokenInformation(token, TOKEN_INTEGRITY_LEVEL, ctypes.byref(label),
                                                      ctypes.sizeof(label)), "SetTokenInformation")
            startup = _StartupInfo()
            startup.cb = ctypes.sizeof(startup)
            startup.dwFlags = STARTF_USESHOWWINDOW
            startup.wShowWindow = show
            block = "".join(f"{k}={v}\0" for k, v in sorted(env.items(), key=lambda kv: kv[0].upper())) + "\0"
            _check(self._advapi32.CreateProcessAsUserW(
                token, args[0], ctypes.create_unicode_buffer(subprocess.list2cmdline(args)), None, None, False,
                CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, ctypes.create_unicode_buffer(block), cwd,
                ctypes.byref(startup), ctypes.byref(info)), "CreateProcessAsUser")
            self._handle, self.pid = info.hProcess, info.dwProcessId
            if not self._runs_low(sid):
                self.kill()
                raise RuntimeError("the process did not get the low integrity level; it was ended before it ran")
            self._kernel32.ResumeThread(info.hThread)
        finally:
            for handle in (own, token, info.hThread):
                if handle:
                    self._kernel32.CloseHandle(handle)
            if sid:
                self._kernel32.LocalFree(sid)

    def _runs_low(self, low_sid: ctypes.c_void_p) -> bool:
        token = wintypes.HANDLE()
        _check(self._advapi32.OpenProcessToken(self._handle, 0x0008, ctypes.byref(token)), "OpenProcessToken")
        buffer = ctypes.create_string_buffer(256)
        size = wintypes.DWORD()
        try:
            _check(self._advapi32.GetTokenInformation(token, TOKEN_INTEGRITY_LEVEL, buffer, len(buffer),
                                                      ctypes.byref(size)), "GetTokenInformation")
            label = ctypes.cast(buffer, ctypes.POINTER(_SidAndAttributes)).contents
            return bool(self._advapi32.EqualSid(label.Sid, low_sid))
        finally:
            self._kernel32.CloseHandle(token)

    def poll(self) -> int | None:
        if self.returncode is None and self._kernel32.WaitForSingleObject(self._handle, 0) != WAIT_TIMEOUT:
            code = wintypes.DWORD()
            _check(self._kernel32.GetExitCodeProcess(self._handle, ctypes.byref(code)), "GetExitCodeProcess")
            self.returncode = code.value
            self._kernel32.CloseHandle(self._handle)
        return self.returncode

    def wait(self, timeout: float | None = None) -> int:
        if self.returncode is None:
            wait_ms = INFINITE if timeout is None else int(timeout * 1000)
            if self._kernel32.WaitForSingleObject(self._handle, wait_ms) == WAIT_TIMEOUT:
                raise subprocess.TimeoutExpired(self.args, timeout or 0.0)
        code = self.poll()
        assert code is not None
        return code

    def kill(self) -> None:
        if self.poll() is None:
            self._kernel32.TerminateProcess(self._handle, 1)
