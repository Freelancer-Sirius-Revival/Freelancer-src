"""The functions of a module with their source places, read from its PDB with dbghelp.dll."""

from __future__ import annotations

import ctypes
import re
from ctypes import wintypes
from dataclasses import dataclass
from pathlib import Path

SYM_TAG_FUNCTION = 5
SYMOPT_UNDNAME = 0x2
SYMOPT_LOAD_LINES = 0x10
MAX_NAME = 2000
# Address the modules are loaded at for the lookup; no code runs.
LOAD_BASE = 0x10000000


@dataclass(frozen=True)
class Function:
    name: str
    address: int  # from the start of the module's image
    size: int
    file: str
    line: int


class _SymbolInfo(ctypes.Structure):
    _fields_ = [("SizeOfStruct", wintypes.ULONG), ("TypeIndex", wintypes.ULONG),
                ("Reserved", ctypes.c_uint64 * 2), ("Index", wintypes.ULONG), ("Size", wintypes.ULONG),
                ("ModBase", ctypes.c_uint64), ("Flags", wintypes.ULONG), ("Value", ctypes.c_uint64),
                ("Address", ctypes.c_uint64), ("Register", wintypes.ULONG), ("Scope", wintypes.ULONG),
                ("Tag", wintypes.ULONG), ("NameLen", wintypes.ULONG), ("MaxNameLen", wintypes.ULONG),
                ("Name", ctypes.c_char * MAX_NAME)]


class _Line(ctypes.Structure):
    _fields_ = [("SizeOfStruct", wintypes.DWORD), ("Key", ctypes.c_void_p), ("LineNumber", wintypes.DWORD),
                ("FileName", ctypes.c_char_p), ("Address", ctypes.c_uint64)]


_ENUM_CALLBACK = ctypes.WINFUNCTYPE(wintypes.BOOL, ctypes.POINTER(_SymbolInfo), wintypes.ULONG, ctypes.c_void_p)


def _dbghelp() -> ctypes.WinDLL:
    dll = ctypes.WinDLL("dbghelp", use_last_error=True)
    dll.SymInitialize.argtypes = [wintypes.HANDLE, ctypes.c_char_p, wintypes.BOOL]
    dll.SymCleanup.argtypes = [wintypes.HANDLE]
    dll.SymSetOptions.argtypes = [wintypes.DWORD]
    dll.SymLoadModuleEx.argtypes = [wintypes.HANDLE, wintypes.HANDLE, ctypes.c_char_p, ctypes.c_char_p,
                                    ctypes.c_uint64, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD]
    dll.SymLoadModuleEx.restype = ctypes.c_uint64
    dll.SymEnumSymbols.argtypes = [wintypes.HANDLE, ctypes.c_uint64, ctypes.c_char_p, _ENUM_CALLBACK, ctypes.c_void_p]
    dll.SymGetLineFromAddr64.argtypes = [wintypes.HANDLE, ctypes.c_uint64, ctypes.POINTER(wintypes.DWORD),
                                         ctypes.POINTER(_Line)]
    return dll


def read_functions(module: Path) -> list[Function]:
    """Every function of `module` (EXE or DLL with its PDB beside it) that has a source line."""
    dll = _dbghelp()
    process = wintypes.HANDLE(0x7F01)
    dll.SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES)
    if not dll.SymInitialize(process, str(module.parent).encode("mbcs"), False):
        raise RuntimeError(f"SymInitialize failed ({ctypes.get_last_error()})")
    try:
        base = dll.SymLoadModuleEx(process, None, str(module).encode("mbcs"), None, LOAD_BASE,
                                   module.stat().st_size * 2, None, 0)
        if base == 0:
            raise RuntimeError(f"No symbols for {module} ({ctypes.get_last_error()})")
        found: list[tuple[str, int, int]] = []

        def take(info, _size, _context) -> bool:
            symbol = info.contents
            if symbol.Tag == SYM_TAG_FUNCTION:
                found.append((symbol.Name.decode("latin1"), symbol.Address, symbol.Size))
            return True

        dll.SymEnumSymbols(process, base, b"*", _ENUM_CALLBACK(take), None)
        functions = []
        for name, address, size in found:
            line = _Line(SizeOfStruct=ctypes.sizeof(_Line))
            offset = wintypes.DWORD()
            if dll.SymGetLineFromAddr64(process, address, ctypes.byref(offset), ctypes.byref(line)):
                functions.append(Function(name, address - base, size, line.FileName.decode("mbcs"), line.LineNumber))
        return functions
    finally:
        dll.SymCleanup(process)


_TEMPLATE_ARGUMENTS = re.compile(r"(?<!operator)<(?!lambda)[^<>]*>")


def plain_name(name: str) -> str:
    """The name without template arguments, so all instances of a template count as one function."""
    name = name.replace("`anonymous namespace'", "(anonymous)").replace("`anonymous-namespace'", "(anonymous)")
    while True:
        shorter = _TEMPLATE_ARGUMENTS.sub("", name)
        if shorter == name:
            return name
        name = shorter
