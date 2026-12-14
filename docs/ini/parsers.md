# INI parsing

Freelancer reads `freelancer.ini`, game data and saves with Common.dll's `INIReader` (`INI_Reader` in retail). `dacom.dll` uses its own `IProfileParser` for `DACOM.INI` and `DACOMsrv.ini`. Only DACOM supports `@include`.

Neither parser calls the Win32 profile API (`GetPrivateProfileString`). `luaprofile.dll` also implements `IProfileParser`, but reads Lua globals.

## Parsers by file type

| Parser | Used for | Implemented in |
|---|---|---|
| `INI_Reader` (text and BINI) | `freelancer.ini`, every file listed in its `[Data]` section, every file found by name inside another INI, `InitialWorld.ini`, `.fl` save and template files (text only) | [INIReader.cpp](../../src/Game/Common/INI/INIReader.cpp), [TextFile.cpp](../../src/Game/Common/INI/TextFile.cpp), declared in [INIReader.h](../../src/include/Common/INIReader.h) |
| DACOM `IProfileParser` | `DACOM.INI` (client) and `DACOMsrv.ini` (server), plus the engine modules that query it for their own sections (see [engine-dacom.md](engine-dacom.md)) | `INILexer` / `INIDatabase` in [INIParser.cpp](../../src/Engine/DACOM/INIParser.cpp) |

No INI parser calls appear in ximage, x86math, ReadFile, RemoteClient, RemoteServer, RemoteCommon, rpclocal, Editor, Thorn, IVP, qhull, zlib, SoundStreamer, flmaterials, imeui, movie.

The render pipeline uses a separate parser in [Mgsdb.cpp](../../src/Engine/RP9/Mgsdb.cpp) for the hardware compatibility rules in `flconfigdatabase.txt`. The `[RenderPipeline] MGSDB` setting in `DACOM.INI` supplies its path.

The client writes `PerfOptions.ini`, the server writes [.fl saves](saves-and-initial-world.md), and Content generates [three path tables](data-driven-files.md).

## `INI_Reader`

### Opening a file and detecting the format

* `Open(path, fatal)` maps the file into memory. If the first 12 bytes form a valid `BINI` header (magic `BINI`, and `StringTableOffset` smaller than the file size) the reader decodes binary records. Otherwise it reads text. The file extension has no effect, and there is no separate call to force text mode. The `Version` field is not validated (retail data files carry `1`).
* `Open` returns `false` on failure. With `fatal = true`, it first calls the host's fatal-error hook (error code 200). Every call site in the decomp passes `false` except the key-map loader in the client.
* `open_memory(buffer, bytes)` opens a copy of a memory block and is **always text**; BINI data is never recognised there. It is used for `.fl` save/template contents after they have been decoded (see [saves-and-initial-world.md](saves-and-initial-world.md)). A null buffer or zero length returns `false`.
* One reader object can be rewound with `reset()`, searched with `find_header(name)` (which rewinds first), and its position can be saved and restored with `get_state` / `set_state`. Server code uses the latter to scan a save for `[Time]` and then continue from where it was.
* Of the 1,252 INI files in the retail `DATA` folder, 1,251 are BINI. Only `InitialWorld.ini` uses text. `DATA` is not part of this repository.

### Iteration model

The following pseudocode uses retail names. In the decomp, look for `INIReader`, `Open`, `ReadHeader`, `IsHeader`, `ReadValue`, `IsValue` and getters such as `GetValueInt`.

```
INI_Reader Reader;
if (Reader.open(Path, false))
    while (Reader.read_header())          // next [Section]
        if (Reader.is_header("Name"))
            while (Reader.read_value())   // next key = value line of this section
                if (Reader.is_value("key"))
                    ... Reader.get_value_*(index) ...
```

* `ReadHeader()` advances to the next section and returns `false` at end of file. Values of the previous section that were not consumed are skipped.
* `read_value()` advances to the next key of the current section and returns `false` when the section ends. In text mode the section ends at the next line whose first non-blank character is `[`, which is left for the following `ReadHeader()`.
* Some readers identify values **by position**, ignoring the section or key name. In these files, such as the `[Group]` blocks of `InitialWorld.ini`, line order matters.
* Matching with `is_header` / `is_value` is **case-insensitive** (DACOM's `stricmp`). Repeated sections and repeated keys are all delivered, in file order; whether a later one overrides an earlier one or they accumulate is decided by each reader and noted on the page for that file. There is no built-in default mechanism: "default when missing" means whatever the destination variable was initialised to.
* Most readers silently ignore unknown keys. A few call a logger for "unknown ini parameter", but retail and the decomp both compile out that message.

### Text grammar

| Element | Rule |
|---|---|
| Line ending | `\n`, `\r`, `\r\n` or `\n\r`. A line is read in a window of at most 1023 bytes; a longer line is split and the rest is treated as the next line. |
| Blank characters | Only space and tab are skipped or trimmed. |
| Section | A line whose first non-blank character is `[`. The name is everything up to the first `]` (trailing blanks trimmed); anything after `]` on the line is ignored. A section whose name starts with `;` (for example `[;TextureLibrary]`) is treated as commented out and skipped. Lines before the first section are ignored. |
| Key / value | `name = params`. The name runs up to the first `=` or `;` and is trimmed, so names may contain spaces (`data path`). The parameter string is everything after the `=` up to the first `;`, with leading and trailing blanks trimmed. A line without `=` is a key with empty parameters (this is how `bin\freelancer.ini` writes `bases`, and how `.fl` templates write `%%PACKAGE%%`). |
| Comments | `;` starts a comment: at the start of a line (after blanks), or after a value. Because `;` ends the parameter string, a value can never contain `;`. There is no `//` or `/* */` comment syntax in the parser (the `.fl` loaders add a pseudo block comment of their own, see the saves page). |
| Quoting, escapes, continuation | None. Quotes are ordinary characters (the one exception is the char literal in number parsing, below). |
| `@include` | **Not supported** by `INI_Reader`. Only the DACOM parser has it. |
| Maximum sizes | Section name, key name and parameter string are each held in a 0x400-byte buffer. |

### Parameters and getters

Getters number comma-separated fields from zero and trim leading and trailing blanks. Missing fields return `""`, `0` or `0.0`. In BINI mode, the reader first displays a `MessageBox` titled "ERROR" with the message "header [..] value .. missing parameter N".

| Call | Text file | BINI file |
|---|---|---|
| `GetNumParameters()` | 0 for an empty parameter string, otherwise 1 + number of commas | stored parameter count |
| `is_value_empty(i)` | field `i` is empty or absent | no value or `i` out of range |
| `GetValueString(i)` | field `i` as text | parameter `i` formatted as text (ints as `%d`, floats as `%g`) |
| `GetValueString()` | the whole parameter string | all parameters joined with `", "` |
| `get_value_int(i)` | MSVCRT `atoi` of the field | byte/int as is, float truncated, string through `atoi` |
| `get_value_float(i)` / `value_num(i)` | `ParseNumber` of the field (below), returned as `double` | byte/int/float converted, string through `atof` |
| `get_value_bool(i)` | see below | byte/int non-zero, float non-zero, string `true`/`false` else `atoi != 0` |
| `GetValueWstring()` | whole parameter string widened with `mbstowcs` | joined parameters widened |
| `GetVector()` | `get_value_float(0..2)` | same |
| `GetLinePtr()` | `"key = params"` | `"key = joined params"` |

* `GetValueString` returns a pointer into a shared static buffer. Copy the string before calling another getter. Several readers rely on this (for example the `[Error] log` reader copies the name first).
* `get_value_int` uses an `atoi` that **wraps modulo 2^32** like the 2003 MSVCRT, so hashed IDs written as large decimals (for example `2926089285`) round-trip into an `unsigned int`. It does not understand hex (`0x10` reads as 0) and ignores a fractional part (`1.5` reads as 1).
* The BINI file header lets typed values round-trip: integer, float and string parameters are stored with their type, so none of the text-number rules below apply to BINI data.

### Number parsing (text)

`get_value_float` / `value_num` run the field through `ParseNumber`:

* An optional `+`, then an optional `-`.
* `0x`/`0X` prefix: hexadecimal, optionally with a `.` fraction.
* `'c'`: a character literal, the value is the character code (the sign is ignored).
* A trailing `d` (decimal) or `b` (binary) after a run of digits, or a single hex digit followed by a lowercase `h`, selects another base. Otherwise the field is parsed as a decimal with the C `atof`, so `.5`, `-2` and `1e3` work.
* Out-of-range digits for a chosen base produce a warning and stop the parse.

The standalone function `ValueNum(text, index)` in the same file is different: it uses plain `atof` (so `0x10` reads as 0). Reader code that needs `ParseNumber` behaviour goes through `INIReader::GetValueFloat`.

### Boolean parsing (text)

`get_value_bool` accepts exactly `true` or `1` (true) and `false` or `0` (false), case-insensitively. Any other word (`yes`, `on`, empty) logs "Invalid bool value ... in .ini file" through the error handler and returns `false`. This is why a boolean key with no value is `false` plus an error line.

### Known hazards

* Retail's shared buffers are fixed-size (0x100 bytes for the BINI join and line buffers, 0x400 for text names); retail overruns them on very long values. The decomp enlarges some buffers and adds bounds checks, but very long values can still be truncated.
* On a BINI reader, `is_value`, `get_name_ptr` and `GetNumParameters` called while no value is current (before the first `read_value`, or after it returned `false`) dereference null, in retail and in the decomp. The typed getters (`get_value_*`) return a neutral value instead.

## DACOM `IProfileParser`

The DACOM component manager loads its INI database once at startup. Engine DLLs call `QueryInterface` on the manager to obtain `IProfileParser` and read their sections of `DACOM.INI`.

| Aspect | Behaviour |
|---|---|
| Tokens | Words are separated by space, tab, CR, LF and the characters `[ ] ; =`. `;` starts a comment that runs to the end of the line. `[`, `]`, `=` are single-character tokens. |
| Sections | `[` words `]`; the words are joined with single spaces. Sections are kept sorted case-insensitively. **Duplicate sections are kept**; a lookup returns the first one that was added. |
| Lines | `key = value`. Keys and values are phrases: the words are re-joined with single spaces, so tabs and repeated blanks collapse. If several words precede the `=`, the key is "first word + space + remaining words". A line without `=` is stored as a bare key with no value (this is how the `[Libraries]` DLL names and the `[System]` component names are stored). `=` and `[` inside a value are kept as text. |
| Lookup | `OpenSection(name, 3)` returns a handle (only flag value 3 is answered). `GetString(handle, key, buf, n)` returns the **first** key in that section that compares equal case-insensitively and gives its length (0 when missing or empty). `ReadLine(handle, i, buf, n)` returns the i-th line (0-based) as `key = value` or the bare key, so repeated keys and bare lines are only reachable this way. |
| `@include <file>` | Parsed inline. A relative path is resolved against the directory of the file that contains the directive; an include that cannot be opened is silently ignored. |
| Errors | Malformed input does not produce messages. A line that begins with `=` or `]`, or an over-long phrase, hits a `__debugbreak()` as in retail. A `key = value` line before the first `[section]` dereferences a null section and crashes, as in retail. |
| Value types | The parser only stores text. Each module converts values itself. Typical copies of the helper accept `true`/`yes` and `false`/`no`, treat text containing `x` as hexadecimal, and otherwise use `atoi`; see [engine-dacom.md](engine-dacom.md) for what each module accepts. |

Loading order of the configuration file (`DALib::Startup(hwnd, iniPath)`, see [DALib.cpp](../../src/Engine/DALib/DALib.cpp)):

1. Use the supplied path. The server passes `DACOMsrv.ini` and the client leaves it unset.
2. Without an explicit path, try `DACOM.INI` in the working directory.
3. If that file is unreadable, try `DACOM.INI` next to `DALib.dll`.

If loading fails, start-up stops with "ERROR: creating DACOM with INI file". After parsing, the DACOM manager reads `[DACOM]` (`DllPath`, `IgnoreDACOMEnv`) and loads every line of `[Libraries]`. A `DllPath` that is not absolute is resolved against the **executable's** directory (leading `.\` and `..\` are handled). Unless `IgnoreDACOMEnv` is true (`true` or any non-zero number; `false` or `0` keeps the environment variable active), the environment variable `DACOM` replaces `DllPath` if it is set. The full key list is in [engine-dacom.md](engine-dacom.md).

## File path resolution

| Mechanism | What it does |
|---|---|
| Config file location | Client: `Freelancer.ini` in the current working directory (compiled-in name, no command-line override in the code). Server (`FLServer.exe`): `freelancer.ini` in the directory of the server executable, and a second file `SrvLocal-freelancer.ini` next to it that is read with the same reader. The single-player server (loaded into the client process) is handed the client's path. |
| Data path | `[Freelancer] data path` of `freelancer.ini` (client default `..\Data`, the server key is spelled `Data path`; keys are case-insensitive). `DALib::OpenData(path)` creates the *Data file system*, a DACOM file system rooted at that directory. The string is used as given (a trailing `\` is ensured); a relative value is therefore interpreted by the operating system against the working directory of the process. |
| `GetFileSysPath(out, rel, fs)` | If `rel` is absolute (starts with `\`, or has `:` as its second character) it is copied unchanged. Otherwise `rel` is joined to the root of `fs`; `fs == nullptr` means the Data file system. This is how every file named in `[Data]` is found. |
| `GetFullFilename(rel)` | Same join against the Data file system, then expanded to a full path. Used by the shape/texture-panel loaders. |
| `OpenContentDataINI(rel, reader)` | Content module helper: root of the Data file system + `rel`, then `INIReader::Open(path, false)`. Used by the mission and AI loaders (38 call sites in `src/Game/Content`). |
| Universe-relative files | `Universe::Startup` creates a second file system rooted at the directory of `universe.ini`; system files named by `[System] file` are joined to that root (`Systems\<Sys>\<Sys>.ini`). Other references (base files, room files, asteroid fields ...) are written relative to the Data root. See [systems-and-bases.md](systems-and-bases.md) and [data-driven-files.md](data-driven-files.md). |
| User data | Saves live under `<My Documents>\My Games\Freelancer` (`GetUserDataPath`), local per-user data under the local application-data folder (`GetUserLocalDataPath`). |
| Beside the executable | Some files are read from the directory of the running executable rather than from Data: the new-character templates (`NewCharacter.fl`, `MPNewCharacter.fl`, `NewPlayer.fl`) and `flconfigdatabase.txt`. |

Relevant sources: [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp), [DataPath.cpp](../../src/Game/Content/Core/DataPath.cpp), [DALib.cpp](../../src/Engine/DALib/DALib.cpp), [Config.cpp](../../src/Freelancer/Client/Core/Config.cpp), [ServerControl.cpp](../../src/FLServer/ServerControl.cpp).

## Conventions used in the other pages

* A **key table** has the columns `Key | Type | Default | Meaning / allowed values | Source`. *Type* is one of `string`, `int`, `float`, `bool`, `id` (a nickname string that the reader hashes to a 32-bit ID with `CreateID`, or a number that is used as the ID directly), `path` (file name relative to the Data path unless stated), or a list in brackets such as `[float, float, float]` for comma-separated positional parameters (parameter 0, 1, 2 ...).
* *Default* is the value the destination variable holds when the key is absent. "none" means the reader has no initial value of its own, "not validated" means the code accepts anything and does not range-check or enumerate it.
* "Allowed values" are only listed when the code compares against a fixed set (`stricmp` chains, tables, enums). Where the code does not validate, the page says "not validated" rather than guessing.
* **Repeated** means the key may appear several times in one section and every occurrence is used; **last wins** or **first wins** is written explicitly when a later or earlier occurrence replaces the rest.
* **Source** is a relative link to the file that contains the reader. Names of functions are given when a file has several readers.
* Examples illustrate individual keys. The repository excludes the copyrighted retail `DATA` folder.
* All INI keys and section names are case-insensitive unless a page says otherwise. Nickname strings are lower-cased by `CreateID` before they are hashed (names longer than 255 bytes are truncated), so IDs derived from nicknames are case-insensitive too. Other value comparisons (`stricmp` or `strcmp`) are noted where they matter.
