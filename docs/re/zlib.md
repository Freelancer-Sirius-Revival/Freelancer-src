# zlib.dll

`zlib.dll` is the third-party compression library (zlib and MiniZip) that `DALib.dll` uses through `DPNetCodec` to compress DirectPlay packets. This page documents the ABI that the decomp's build of the DLL keeps. DALib is the only module that imports it. DACOM does not load it. The decomp builds zlib 1.3.1 from `src/ThirdParty/zlib/` into `bin\zlib.dll` with `__stdcall` (`ZLIB_WINAPI`) calling convention and the original 1.1.4 ordinal table (`src/ThirdParty/zlib/zlib.def`).

See [third_party.md](../third_party.md#zlib) for the full version comparison, `DPNetCodec` parameters, and upstream/original compatibility notes.

## ABI & export constraints

- **Calling convention:** `__stdcall` (`ZLIB_WINAPI`), undecorated via `.def` (`gzprintf` is cdecl). A standard cdecl `zlib1.dll` in its place corrupts the stack.
- **Ordinal table:** Base 1, 87 slots, 65 named exports (empty reserved slots: 42–60, 69, 79, 85). `DALib` imports 8 functions by ordinal, so their ordinals must not change: `4 deflate`, `6 deflateEnd`, `8 deflateInit_`, `10 deflateReset`, `19 inflate`, `20 inflateEnd`, `22 inflateInit_`, `23 inflateReset`.
- **Version reporting:** `zlibVersion` is aliased to `FreelancerZlibVersion` (`src/ThirdParty/zlib/ZlibVersion.c`), which returns `"1.1.4"` as the original does. `z_stream` is 56 bytes on Win32.
- **Loading:** PE import of `DALib.dll` (not listed in `DACOM.INI [Libraries]`). Do not place this `WINAPI` DLL on a search path used by applications expecting a cdecl `zlib1.dll`.
