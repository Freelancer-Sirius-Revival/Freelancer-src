# INI parsing

Freelancer reads `freelancer.ini`, game data and saves with Common.dll's `INIReader` (`INI_Reader` in the original). `dacom.dll` uses its own `IProfileParser` for `DACOM.INI` and `DACOMsrv.ini`. Only DACOM supports `@include`.

## Parsers by file type

| Parser | Used for | Implemented in |
|---|---|---|
| `INIReader` (text and BINI) | `freelancer.ini`, game data, `InitialWorld.ini` and decoded `.fl` saves and templates (text only) | [INIReader.cpp](../../src/Game/Common/INI/INIReader.cpp), [TextFile.cpp](../../src/Game/Common/INI/TextFile.cpp), [INIReader.h](../../src/include/Common/INIReader.h) |
| DACOM `IProfileParser` | `DACOM.INI` (client) and `DACOMsrv.ini` (server), plus the engine modules that query it for their own sections (see [engine-dacom.md](engine-dacom.md)) | `INILexer` / `INIDatabase` in [INIParser.cpp](../../src/Engine/DACOM/INIParser.cpp) |

The render pipeline uses a separate parser in [Mgsdb.cpp](../../src/Engine/RP9/Mgsdb.cpp) for the hardware compatibility rules in `flconfigdatabase.txt`. The `[RenderPipeline] MGSDB` setting in `DACOM.INI` supplies its path.

The client writes `PerfOptions.ini`, the server writes [.fl saves](saves-and-initial-world.md), and Content generates [three path tables](data-driven-files.md).

## `INI_Reader`

### Opening a file and detecting the format

* `Open(path, fatal)` maps the file into memory. If the first 12 bytes form a valid `BINI` header (magic `BINI`, and `StringTableOffset` smaller than the file size) the reader decodes binary records. Otherwise it reads text. The file extension has no effect. The `Version` field is not validated (`1` in the stock files).
* `Open` returns `false` on failure. With `fatal = true`, it first calls the host's fatal-error hook (error code 200).
* `OpenMemory(buffer, bytes)` copies a block of text into the reader. The save and template loaders use this after [decoding a `.fl` file](saves-and-initial-world.md). It skips BINI detection and rejects a null buffer or zero length.
* `Reset()` rewinds the reader. `FindHeader(name)` rewinds before searching. `GetState` and `SetState` let the server scan a save for `[Time]` and then resume at its previous position.
* Of the 1,252 INI files in the stock `DATA` folder, 1,251 are BINI. Only `InitialWorld.ini` uses text.

### Turning a BINI file into text

A text editor cannot open a BINI file. The script [`bini_to_text.py`](../../tools/bini_to_text.py) writes it as a text file. It needs Python 3 and no other file of the repository.

```text
python bini_to_text.py "C:\Freelancer\DATA\UNIVERSE\universe.ini" universe.ini
python bini_to_text.py "C:\Freelancer\DATA" DATA-text
```

The second line decodes a folder with its subfolders. The script does not overwrite files: write the text to a new path, keep a copy of the game's file, then put the text file in its place under the same name. The game reads the text file as it reads the BINI file.

The script writes a number with as many digits as its 32-bit value needs. Comments are not in the result, because the format does not store them.

### Iteration model

This example reads the first field of each `count` line in every `[Items]` section.

```cpp
INIReader reader;
if (reader.Open(path, false))
{
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Items"))
            continue;

        while (reader.ReadValue())
        {
            if (reader.IsValue("count"))
                total += reader.GetValueInt(0);
        }
    }
}
```

* `ReadHeader()` advances to the next section and returns `false` at end of file. Values of the previous section that were not read are skipped.
* `ReadValue()` advances to the next key of the current section and returns `false` when the section ends. In text mode the section ends at the next line whose first non-blank character is `[`, which is left for the following `ReadHeader()`.
* Some readers identify values **by position**, ignoring the section or key name. In these files, such as the `[Group]` blocks of `InitialWorld.ini`, line order matters.
* `IsHeader` and `IsValue` ignore case. The reader returns repeated keys and sections in file order. Each loader decides which values to keep.
* A loader ignores keys it does not test for. Some loaders log a warning for them.
* After `WarnUnknownNames()` the reader logs each section that matched no `IsHeader` call and each key that matched no `IsValue` call before the next one was read. The loaders of game data in Common, Content and the client use it, and the loader of fuses in the server. A loader that recognises a name without these calls confirms it with `AcceptName()`. The table given to the call has the names without a warning: `READ_ELSEWHERE` for those of another reader of the same file, for example the client's keys on FLServer, and `READ_NOWHERE` for unused ones in the original's own files. [CommonFileNames.h](../../src/Game/Common/INI/CommonFileNames.h) has the tables of Common, [ServerFileNames.h](../../src/Game/Server/ServerFileNames.h) that of the server, [ContentFileNames.h](../../src/Game/Content/Core/ContentFileNames.h) those of Content and [ClientFileNames.h](../../src/Freelancer/Client/Common/ClientFileNames.h) those of the client.

### Text grammar

| Element | Rule |
|---|---|
| Line ending | `\n`, `\r`, `\r\n` or `\n\r`. A line is read in a window of at most 1,023 bytes; a longer line is split and the rest is treated as the next line. |
| Blank characters | Only space and tab are skipped or trimmed. |
| Section | A line whose first non-blank character is `[`. The name is everything up to the first `]` (trailing blanks trimmed); anything after `]` on the line is ignored. A section whose name starts with `;` (for example `[;TextureLibrary]`) is treated as commented out and skipped. Lines before the first section are ignored. |
| Key / value | `name = params`. The name runs up to the first `=` or `;` and is trimmed, so names may contain spaces (`data path`). The parameter string is everything after the `=` up to the first `;`, with leading and trailing blanks trimmed. A line without `=` is a key with empty parameters (this is how `bin\freelancer.ini` writes `bases`, and how `.fl` templates write `%%PACKAGE%%`). |
| Comments | `;` starts a comment: at the start of a line (after blanks), or after a value. Because `;` ends the parameter string, a value can never contain `;`. There is no `//` or `/* */` comment syntax in the parser (the `.fl` loaders add a pseudo block comment of their own, see the saves page). |
| Quoting, escapes, continuation | None. Quotes are ordinary characters (the one exception is the char literal in number parsing, below). |
| `@include` | **Not supported** by `INIReader`. |
| Maximum sizes | Section name, key name and parameter string are each held in a 0x400-byte buffer. |

### Parameters and getters

Getters number comma-separated fields from zero and trim leading and trailing blanks. Missing fields return `""`, `0` or `0.0`. In BINI mode, the reader first displays a `MessageBox` titled "ERROR" with the message "header [..] value .. missing parameter N".

| Call | Text file | BINI file |
|---|---|---|
| `GetNumParameters()` | 0 for an empty parameter string, otherwise 1 + number of commas | stored parameter count |
| `IsValueEmpty(i)` | field `i` is empty or absent | no value or `i` out of range |
| `GetValueString(i)` | field `i` as text | parameter `i` formatted as text (ints as `%d`, floats as `%g`) |
| `GetValueString()` | the whole parameter string | all parameters joined with `", "` |
| `GetValueInt(i)` | MSVCRT `atoi` of the field | byte/int as is, float truncated, string through `atoi` |
| `GetValueFloat(i)` / `ValueNum(i)` | `ParseNumber` of the field (below), returned as `double` | byte/int/float converted, string through `atof` |
| `GetValueBool(i)` | see below | byte/int non-zero, float non-zero, string `true`/`false` else `atoi != 0` |
| `GetValueWstring()` | whole parameter string widened with `mbstowcs` | joined parameters widened |
| `GetVector(first)` | `GetValueFloat` of `first`, `first + 1` and `first + 2`; `first` is 0 when omitted | same |
| `GetLinePtr()` | `"key = params"` | `"key = joined params"` |

* Copy [`GetValueString(i)`](../../src/Game/Common/INI/INIReader.cpp) before reading another field. Text fields and formatted BINI numbers use shared buffers. BINI strings point into the string table. The overload without an index returns the whole value from the reader's own buffer.
* `GetValueInt` uses an `atoi` that **wraps modulo 2^32** like the 2003 MSVCRT, so hashed IDs written as large decimals (for example `2926089285`) round-trip into an `unsigned int`. It does not understand hex (`0x10` reads as 0) and ignores a fractional part (`1.5` reads as 1).
* BINI stores each parameter with its type (integer, float or string), so none of the text-number rules below apply to BINI data.

### Number parsing (text)

`GetValueFloat` / `ValueNum` run the field through `ParseNumber`:

* An optional `+`, then an optional `-`.
* `0x`/`0X` prefix: hexadecimal, optionally with a `.` fraction.
* `'c'`: a character literal, the value is the character code (the sign is ignored).
* A trailing `d` (decimal) or `b` (binary) after a run of digits, or a single hex digit followed by a lowercase `h`, selects another base. Otherwise the field is parsed as a decimal with the C `atof`, so `.5`, `-2` and `1e3` work.
* Out-of-range digits for a chosen base produce a warning and stop the parse.

The standalone function `ValueNum(text, index)` in the same file is different: it uses plain `atof` (so `0x10` reads as 0). Reader code that needs `ParseNumber` behaviour calls `INIReader::GetValueFloat`.

### Boolean parsing (text)

`GetValueBool` accepts `true` or `1` for true and `false` or `0` for false, ignoring case. Any other input, including `yes`, `on` or an empty field, logs `Invalid bool value ... in .ini file` and returns false.

### Known hazards

* The original's shared buffers are fixed-size (0x100 bytes for the BINI join and line buffers, 0x400 for text names), and the original overruns them on very long values. The decomp enlarges some buffers and adds bounds checks, but very long values can still be truncated.
* Call `IsValue`, `GetNamePtr` and `GetNumParameters` only after `ReadValue` returns true. Without a current BINI record they return false, an empty name and 0, and the typed getters return a neutral value. In a text file they can still return the key read before.

## DACOM `IProfileParser`

The DACOM component manager loads its INI database once at startup. Engine DLLs call `QueryInterface` on the manager to obtain `IProfileParser` and read their sections of `DACOM.INI`.

| Aspect | Behaviour |
|---|---|
| Tokens | Words are separated by space, tab, CR, LF and the characters `[ ] ; =`. `;` starts a comment that runs to the end of the line. `[`, `]`, `=` are single-character tokens. |
| Sections | `[` words `]`; the words are joined with single spaces. Sections are kept sorted case-insensitively. **Duplicate sections are kept**; a lookup returns the first one that was added. |
| Lines | `key = value`. Keys and values are phrases: the words are re-joined with single spaces, so tabs and repeated blanks collapse. A line without `=` is stored as a bare key with no value (this is how the `[Libraries]` DLL names and the `[System]` component names are stored). `=`, `[` and `]` inside a value are kept as text. |
| Lookup | `OpenSection(name, 3)` returns a handle (only flag value 3 is answered). `GetString(handle, key, buf, n)` returns the **first** key in that section that compares equal case-insensitively and gives its length (0 when missing or empty). `ReadLine(handle, i, buf, n)` returns the i-th line (0-based) as `key = value` or the bare key, so repeated keys and bare lines are only reachable this way. |
| `@include <file>` | Parsed inline. A relative path is resolved against the directory of the file that contains the directive; an include that cannot be opened is ignored without a message. |
| Errors | A stray `=` or `]`, an over-long word and a `key = value` line before the first `[section]` are skipped with a warning. A key, value or section name of more than 1,021 characters ends the parse of that file with a warning. A section line without `]` at its end is ignored without a message, so the keys below it are added to the section before it. |
| Value types | The parser only stores text. Each module converts values itself. Typical copies of the helper accept `true`/`yes` and `false`/`no`, treat text containing `x` as hexadecimal, and otherwise use `atoi`; see [engine-dacom.md](engine-dacom.md) for what each module accepts. |

Loading order of the configuration file (`DALib::Startup(hwnd, iniPath)`, see [DALib.cpp](../../src/Engine/DALib/DALib.cpp)):

1. Use the supplied path. The server passes `DACOMsrv.ini` and the client leaves it unset.
2. Without an explicit path, try `DACOM.INI` in the working directory.
3. If that file is unreadable, try `DACOM.INI` next to `DALib.dll`.

If loading fails, startup stops with "ERROR: creating DACOM with INI file". After parsing, the DACOM manager reads `[DACOM]` (`DllPath`, `IgnoreDACOMEnv`) and loads every line of `[Libraries]`. A `DllPath` that is not absolute is resolved against the **executable's** directory (leading `.\` and `..\` are resolved). Unless `IgnoreDACOMEnv` is true (`true` or any non-zero number; `false` or `0` keeps the environment variable active), the environment variable `DACOM` replaces `DllPath` if it is set. The full key list is in [engine-dacom.md](engine-dacom.md).

## File path resolution

| Mechanism | What it does |
|---|---|
| Config file location | Client: `Freelancer.ini` in the current working directory (compiled-in name, no command-line override in the code). Server (`FLServer.exe`): `freelancer.ini` in the directory of the server executable, then `SrvLocal-freelancer.ini` next to it, whose values override those of the first file. The single-player server (loaded into the client process) receives the client's path. |
| Data path | `[Freelancer] data path` of `freelancer.ini` (client default `..\Data`; the server has no default). `DALib::OpenData(path)` creates the *Data file system*, a DACOM file system rooted at that directory. The string is used as given (a trailing `\` is ensured); a relative value is therefore interpreted by the operating system against the working directory of the process. |
| `GetFileSysPath(out, rel, fs)` | A leading `\` or a colon in the second position marks an absolute path, which passes through unchanged. Relative paths start at the root of `fs`. A null `fs` selects the Data directory. |
| `GetFullFilename(rel)` | Always prepends the Data directory before expanding to a full path. Use relative paths for shape and texture-panel files. |
| `OpenContentDataINI(rel, reader)` | Content module helper: root of the Data file system + `rel`, then `INIReader::Open(path, false)`. Used by the mission and AI loaders. |
| Universe-relative files | `Universe::Startup` creates a second file system rooted at the directory of `universe.ini`; system files named by `[System] file` are joined to that root (`Systems\<Sys>\<Sys>.ini`). Other references (base files, room files, asteroid fields ...) are written relative to the Data root. See [systems-and-bases.md](systems-and-bases.md) and [data-driven-files.md](data-driven-files.md). |
| User data | [`GetUserDataPath`](../../src/Game/Common/Core/CmnMisc.cpp) places saves and preferences under `<Documents>\My Games\Freelancer` by default. [`[Paths] folders_beside_game`](decomp_extended.md#paths) moves the root to the folder above `EXE`. `GetUserLocalDataPath` still uses local application data for logs. |
| Beside the executable | Some files are read from the directory of the running executable rather than from Data: the new-character templates (`NewCharacter.fl`, `MPNewCharacter.fl`, `NewPlayer.fl`) and `flconfigdatabase.txt`. |

Relevant sources: [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp), [DataPath.cpp](../../src/Game/Content/Core/DataPath.cpp), [DALib.cpp](../../src/Engine/DALib/DALib.cpp), [Config.cpp](../../src/Freelancer/Client/Core/Config.cpp), [ServerControl.cpp](../../src/FLServer/ServerControl.cpp).

## Conventions used in the other pages

The readers accept text and BINI files, ignore the case of section and key names, and skip unknown sections and keys, unless a page states otherwise. Paths are relative to the [Data directory](#file-path-resolution).

| Type | Getter | Value |
|---|---|---|
| `int` | `GetValueInt` | Decimal number without a fraction. Values above 2^31 wrap, and `0x10` reads as 0. |
| `float` | `GetValueFloat` | Number in any form of [`ParseNumber`](#number-parsing-text). |
| `bool` | `GetValueBool` | [`true`, `1`, `false` or `0`](#boolean-parsing-text); any other text logs an error and is false. |
| `str` | `GetValueString()` | The whole value, commas included. |
| `str[i]` | `GetValueString(i)` | One comma-separated field. |
| `id` | `CreateID` of the text | Hash of a nickname. Nicknames are case-insensitive, and the hash uses at most 255 bytes. |

* `float x3` and `[float, float, float]` are comma-separated fields in this order, counted from index 0.
* The default applies when the key is absent.
* If a key with one value is repeated, the last one counts. "Repeatable" keys add one entry per line.

See [page conventions](README.md#page-conventions) for defaults and validation.
