# ReadFile: files, archives and search paths

`ReadFile.dll` reads almost all game data. This page documents how a file is opened, the UTF archive format and the rules for paths and wildcards. The interfaces are in `src/include/ReadFile/ReadFile.h`, the sources in `src/Engine/ReadFile/`.

## Opening a file

`DALib::OpenData` creates the file system of the folder `DATA`. All other file systems are opened through it: `CreateInstance` with a `FileSystemDesc` opens a file or folder relative to the one that is called.

| `Implementation` | Result |
|---|---|
| `"DOS"` | A folder or file on disk |
| `"UTF"` or null | An archive (`.cmp`, `.3db`, `.mat`, `.txm`, `.ale`, `.sph` and others), or a folder within one |
| `"MEM"` | A buffer in memory, own or of the caller |

- `OpenByDesc` opens a file for `Read`, `GetSize` and `Seek`. Handle 0 is the file system itself.
- `OpenNode` changes the current folder of an archive. `OpenNode("..")` goes back to the parent. Every successful `OpenNode` needs one `OpenNode("..")`, because other code uses the same object.
- `CreateInstance` on an archive gives an object of its own for a folder. It keeps the archive open.
- Only `MEM` can write. Its own buffer grows as needed. A buffer of the caller does not grow, and data that does not fit is cut.
- An archive is mapped into memory and read in place. `MapFileView` gives a pointer into this mapping, which is valid as long as the archive is open.

`SearchPath` has a list of folders separated by `;`. `CreateInstance` tries them from left to right and returns the first success.

## UTF archive format

All numbers are little-endian. The header has 56 bytes:

| Offset | Type | Field |
|---|---|---|
| 0x00 | char[4] | `UTF ` |
| 0x04 | uint32 | Version, 0x101 |
| 0x08 | uint32 | Offset of the nodes |
| 0x0C | uint32 | Size of the nodes |
| 0x10 | uint32 | Offset of the first unused node, or 0. Not read |
| 0x14 | uint32 | Size of a node, 0x2C or 0x0C |
| 0x18 | uint32 | Offset of the names |
| 0x1C, 0x20 | uint32 | Size of the names: reserved, used |
| 0x24 | uint32 | Offset of the data |
| 0x28, 0x2C | uint32 | Unused blocks of the data: offset of the first one, or 0; size of all. Not read |
| 0x30 | FILETIME | Time of writing |

The loader checks the first two fields and the node size and reads the three offsets. All archives of the game have nodes of 0x2C bytes:

| Offset | Type | Field |
|---|---|---|
| 0x00 | uint32 | Offset of the next node in the same folder, 0 for the last one |
| 0x04 | uint32 | Offset of the name |
| 0x08 | uint32 | Attributes; 0x10 is a folder |
| 0x10 | uint32 | Folder: offset of the first child. File: offset of the data |
| 0x1C | uint32 | Size of the data |
| 0x20, 0x24, 0x28 | uint32 | DOS date and time of creation, access and change |

Node offsets count from the first node, name offsets from the names and data offsets from the data.

A node of 0x0C bytes has three fields: bit 31 for a folder and the offset of the name less 4, the offset of the first child or of the data, and the number of children or the size. The nodes of a folder follow each other.

## Paths and wildcards

- `\` and `/` are the same. Names are not case-sensitive.
- A path that starts with `\`, `/` or a drive letter is absolute. In other paths a leading `.\` is dropped, and each leading `..` removes a folder.
- A search in an archive supports `*` and `?`. A pattern without a dot also matches every extension, and a pattern that starts with a dot matches every name. A search on disk uses the rules of Windows.
- `FindFirst` returns `NO_FILE_HANDLE` without a match.
- In an archive, characters above 0x7F in a pattern can match a wrong character. Use ASCII names.

## Changing the interface

`IFileSystem` is used by almost every module. After a change of its functions, build the whole solution: a module with the old layout calls the wrong function.
