# zlib.dll

`DALib.dll` uses `DPNetCodec` and `zlib.dll` to compress DirectPlay packets. DALib is the only module that imports this third-party library (zlib and MiniZip). DACOM does not load it. The decomp builds zlib 1.3.1 from `src/ThirdParty/zlib/` into `bin\zlib.dll` with `__stdcall` (`ZLIB_WINAPI`) calling convention and the original 1.1.4 ordinal table (`src/ThirdParty/zlib/zlib.def`).

See [third_party.md](../third_party.md#zlib) for the full version comparison, `DPNetCodec` parameters, and upstream/retail compatibility notes.

## ABI & export constraints

- **Calling convention:** `__stdcall` (`ZLIB_WINAPI`), undecorated via `.def` (`gzprintf` remains cdecl). Standard cdecl `zlib1.dll` will corrupt the stack.
- **Ordinal table:** Base 1, 87 slots, 65 named exports (empty reserved slots: 42–60, 69, 79, 85). `DALib` imports 8 functions by ordinal that must never move: `4 deflate`, `6 deflateEnd`, `8 deflateInit_`, `10 deflateReset`, `19 inflate`, `20 inflateEnd`, `22 inflateInit_`, `23 inflateReset`.
- **Version reporting:** `zlibVersion` is aliased to `FreelancerZlibVersion` (`src/ThirdParty/zlib/ZlibVersion.c`), returning `"1.1.4"` to match retail; `z_stream` remains 56 bytes on Win32.
- **Loading:** PE import of `DALib.dll` (never listed in `DACOM.INI [Libraries]`). Do not place this `WINAPI` DLL on a search path used by applications expecting a cdecl `zlib1.dll`.
