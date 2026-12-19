# ReadFile.dll

`ReadFile.dll` provides two DACOM components for locating and reading game data.

- The `FileSystem` component in three implementations: DOS (a Win32 directory or file), UTF (a resource archive `.cmp`, `.3db`, `.vms`, `.txm`, `.sph` and others) and MEM (an in-memory buffer).
- The `SearchPath` component (a list of roots separated by `;`).

`DALib::OpenData` opens the `DATA` folder through ReadFile. Almost all game data reads use this interface. This page documents the descriptors, the UTF archive format and the path and search rules of the original DLL.

The implementation is in `src/Engine/ReadFile/`. The public ABI is [src/include/ReadFile/ReadFile.h](../../src/include/ReadFile/ReadFile.h) (`IFileSystem`, `ISearchPath`, `IDataBuffer`, `FileSystemDesc`). The rules for interfaces are in [cross_dll_protocol.md](../cross_dll_protocol.md). `IFileSystem` slots that have no name in the binary are named `SlotNN`.

## Registration

The DLL has no PE exports, only `DllMain`. On attach it registers four factories, with the priorities of the original:

- The DOS singleton (`"FileSystem"`, `0x40000000`).
- An empty UTF object (`"FileSystem"`, `0x80000000`).
- The MEM factory (`"FileSystem"`, `0x80000000`).
- The `SearchPath` factory (`"SearchPath"`, `0x80000000`).

COManager matches the name from the descriptor and tries the factories in order until one returns `GR_OK`. The `Implementation` field of the descriptor selects the implementation.

The components support `1.11_IFileSystem` (DOS, UTF, MEM), `1.11_IDataBuffer` (the MEM buffer and UTF nodes), `1.11_ISearchPath` and `1.11_IComponentFactory`. IIDs are compared bytewise. `DllMain` detach releases the saved `ICOManager` and does not call `UnregisterComponent`.

## `FileSystem` descriptor (`CreateInstance`)

The size is `0x30` or `0x34` (DOS, UTF) or `0x40` (MEM). `SearchPath` is `0x8` (size and name).

| Offset | Field |
|----------|------|
| `+0x00` / `+0x04` | size / name (`"FileSystem"`) |
| `+0x08` | implementation: `"DOS"`, `"UTF"`, `"MEM"` (NULL is allowed for UTF) |
| `+0x0C` | path |
| `+0x10...+0x24` | `CreateFile`: access (`GENERIC_READ`), share, security, disposition (`OPEN_EXISTING`), flags, template |
| `+0x28` | parent (IFS), when opening a child |
| `+0x30` | "find" identifier (only with size `0x34`), `0xFFFFFFFF` means none |

`DALib::OpenData` creates a DOS object for the data directory (size `0x34`, `"DOS"`). The DOS factory handles these cases:

- A directory gives a new DOS object (`0x170` bytes).
- A file with `"DOS"` calls `CreateFileA` (and memory mapping).
- A file with any other implementation calls `ICOManager::CreateInstance` again, with `desc+0x28 = this`. The UTF factory matches `"UTF"`.

An empty path string is accepted (only NULL is rejected). The path is resolved relative to the root of the DOS object.

MEM (`0x40`): `desc+0x28 == 0` and the implementation name is `"MEM"`. When bit 0 of `desc+0x3C` is 0, the buffer is allocated with `VirtualAlloc` of size `desc+0x38`. Otherwise the external pointer `desc+0x34` is wrapped. QI returns `IFileSystem` and `IDataBuffer`.

## UTF archive format

The header is `0x38` bytes:

- `+0x00`: magic `"UTF "` (`0x20465455`).
- `+0x04`: version `0x101`.
- `+0x08`: offset of the node tree.
- `+0x14`: node record size (`0x0C` or `0x2C`, otherwise error `0xFFFFFFFA`).
- `+0x18`: offset of the string block.
- `+0x24`: offset of the data section.

The offsets must be smaller than the file size, and the file size must be greater than `0x38`. The other header fields are not read.

- **Node `0x2C`.** All 3072 UTF files in the original `DATA` folder use this layout. `+0x00` is the offset of the next sibling (a linked list; the terminator is the tree base). `+0x04` is the name offset in the string block. `+0x08` holds the flags (bit `0x10` means directory). `+0x10` is the offset of the first child (directory) or of the data (leaf). `+0x1C` is the data size. `+0x20`, `+0x24` and `+0x28` hold the packed DOS date and time (converted with `DosDateTimeToFileTime`).
- **Node `0x0C`.** Siblings are consecutive records. `+0x00` bit 31 means directory, and the string is the string block plus `(value & 0x7FFFFFFF) + 4`. `+0x04` is the offset of the children or the data. `+0x08` is the child count or size.
- Name lookup uses `stricmp`. The path is split on `\` and `/`, and a leading separator is skipped. A path must end when it reaches a leaf. The file offset for reading is `header[+0x24] + node.data_offset + position`.
- Records are read straight from the mapped file. The tree is not built in memory. The "current node" descriptor (`OpenNode`) is stored in the object. Handle 0 in `Read`, `GetSize` and `Seek` means the root handle of the object.
- `OpenNode(".")` looks for a node with the literal name `"."`. If there is none, the call fails and the current node does not change (the parent is not returned). To go up, callers such as the EngBase hardpoint code pass `".."`, as the original does.
- A nested clone (`CreateInstance` on a UTF object that is already open) opens a subtree by path. It keeps the parent and the topmost archive with `AddRef` and reads through its mapping.

## General rules

- **Path joining** (`FUN_06b75420`, used by DOS and by UTF `+0xA4`): an absolute path (leading `\`, `/` or `X:`) is copied as it is. Otherwise a separator is appended to the root, a leading `.\` is dropped, and each leading `..` removes the previous component. On a buffer overflow it fails. The original has undefined behaviour here: a root of length `OutChars-1` without a trailing separator writes the terminator past the buffer. The callers in the decomp provide a buffer that is one byte larger.
- **Masks** for UTF search: `*` matches the rest of the pattern, `?` matches one character, the comparison ignores case, and `\` is the same as `/`. A pattern without a dot gets `.*`. A pattern that starts with `.` gets a `*` prefix. A name without a dot gets a trailing `.`. The folding table is indexed by a signed byte, so characters `0x80...0xFF` read the 128 bytes of `.data` before the table. The decomp copies them from the PE. DOS `FindFirst` does not use this matcher. It calls Win32 `FindFirstFileA` on the joined path.
- **DOS `FindFirst` is broken in the original.** It reverses the success test after joining the path, so a successful join gives `-1` and `LastError 0xA1`. The decomp searches when the join succeeds and treats `INVALID_HANDLE_VALUE` as the failure. UTF `FindFirst` (for example EngBase's search of the `Cmpnd` node with the mask `"*"`) returns a 1-based search slot number. `FindNext` fills `WIN32_FIND_DATA` with the flags, time, size and name of the node.
- The DOS "write" slots refuse and do nothing (the original has no `WriteFile` import). MEM does the writing: `Write` and the growth of the buffer round the end up to 64 KB.
- Memory-mapping slots `+0x3C`, `+0x40` and `+0x44`: for DOS these do not create a new `CreateFileMapping` or `MapViewOfFile`. They return a token over a mapping that already exists (`protect` must be `2` and `access` must be `4`, otherwise the error is `5`). `+0x44` does not call `UnmapViewOfFile`. For a nested UTF the token gives a pointer into the mapping of the parent. A top-level UTF refuses.
- **`SearchPath`**: `SetPath` splits the string on `;` (empty segments are skipped) and opens the entries from right to left. Each entry is cut at its first component (`\\server\share`, `X:\dir`, or up to the first separator) and opened as a DOS object. The remainder is taken relative to it. `CreateInstance` tries the children in order and returns at the first `0`. Otherwise it returns the result of the last child, or `-6` when there are no children. `GetPath` copies the stored string (buffer `0x108`).

## Differences in the decomp and gaps

- Containers are `std::map` and `std::vector` instead of VC6 trees. MEM uses `CMemDataBuffer` composition instead of multiple-inheritance adaptors.
- The UTF allocator of the `0x0C` walker is not reproduced exactly. The installed data has no `0x0C` format.
- Where the original's result is undefined, the decomp gives a fixed one. The mask comparison reads the 128 bytes before its folding table for characters `0x80...0xFF`, as described above. The decomp limits copies of search directories and node names to the destination buffer size. It also zero-initialises the path buffer where the original ignores the return value of `_fullpath`. See [runtime checks](../deviations.md#all-modules-guards-against-faults-the-original-also-has). The comments at those places in `src/Engine/ReadFile/` describe each one.
- Changing the calling convention of an interface breaks the ABI for every caller, so modules built before and after the change (for example `Shading`, `freelancer` and `ReadFile`) crash into a null vtable slot. A full rebuild of the solution avoids it.
