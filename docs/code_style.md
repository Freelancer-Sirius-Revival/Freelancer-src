# Code style

These rules apply to every change in `src/`. Readable code comes first, as long as the game
behaves the same.

## Steps of a change

1. Find the code. The [DLL inventory](dll_inventory.md) gives the source folder of each module, and the
   lists of [fixed](retail_bugs_fixed.md) and [kept](retail_bugs_kept.md) bugs name the function. The
   [Code Explorer](../tools/explorer/README.md) finds symbols, INI keys and original
   addresses.
2. Build Release. After a change to a header in `src/include`, also build
   [FLHook](../plugins/flhook/README.md#building).
3. Run the [test tier](../tools/harnesses/README.md#test-tiers-pass) of the area. The
   [scenario groups](../tools/harnesses/README.md#scenario-groups) name the scenario of a bug by the ID
   of the bug, for example `npc_loot_transport.ini` for CO-076.
4. Update the documentation: a [change in behaviour](#fixes), a [settings key](#settings-keys), and the
   guides that describe the code. `python -m tools.explorer.generator extract` checks the references of
   the guides and Systems pages to the code.

The decomp adds only [features that existed for Freelancer before it](MISSION.md#features-beyond-the-original).

## What must not change

A cleanup keeps these as in the original:

- gameplay: economy, AI, physics and their parameters
- the contents of packets and files
- the order of calls and writes that other code can observe
- the lifetime of objects

### Forms that give the same result

When two forms give the same result, use the readable one, even if the compiled code differs. For
example, write an ordinary virtual call. A qualified call `Class::Method()` is only for places where
the virtual call would reach a different function, such as an override that calls its base.

For a calculation, the rule depends on the use of the result:

- **Gameplay (also decisions on the server), physics, packets, files:** keep the order of operations
  and the intermediate types. Compare the compiled functions before and after the change and explain
  each difference. If a result still differs from the original, give the largest measured
  difference in a comment at the function, and in [deviations.md](deviations.md) only if a player
  can see it.
- **Only drawn or heard:** use plain vector and matrix operations, without `(double)` casts or split
  intermediate values. Rounding differences are accepted.

Apart from the comparison in the first case, the build, the tests and reading are enough.

## Names

The rules apply to all names, including DLL exports, and take precedence over the original's names.

| Kind | Form | Examples |
|---|---|---|
| Class or struct with virtual functions, own or inherited | `C` and capitalised words | `CShip` |
| Interface | `I` and capitalised words | `IServerImpl` |
| Other class, struct or enum type | capitalised words | `EquipDesc`, `DestroyType` |
| Function-pointer type | ends in `Fn` | `GetClientInterfaceFn` |
| Template type parameter | ends in `Type`, or one letter | `PacketType`, `T` |
| Function | capitalised words | `GetShip` |
| Private or protected member | `m_` | `m_Server` |
| Public field | capitalised words | `AccountName` |
| Static member, variable of one source file | `s_` | `s_System` |
| Variable shared between source files | `g_` | `g_Engine` |
| Constant or enumerator, also inside a function | upper case | `NO_AFFILIATION` |
| Local or parameter | first word in lower case | `maxPlayers` |

- No letter states a type: no `b`, `p`, `dw`, `k`, `S`, `X`, `F` or `G` in front of a name.
- Fields of math types and one-letter fields are in lower case (`x`, `y`, `z`).
- A field is named for its role and never like a type (`Costume BaseCostume`). It does not start
  with `Get`, `Set`, `Is` or `Has`.
- In a member function, no local or parameter has the name of a member.
- A parameter that receives a result starts with `out`. No parameter starts with `in`.
- An enumerator of an unscoped enum starts with the words of its group (`EQUIP_TYPE_NONE`).
- A module tag in front of a function name keeps its underscore (`DACOM_Acquire`). Other function
  names have none.
- Abbreviations are in capitals (`GetShipID`), but in lower case at the start of a local or
  parameter (`iniPath`): AABB, AI, ALE, ARGB, BPS, CD, CLSID, CPU, CRC, CSV, DA, DB, DDS, DP, FL,
  FX, GF, GPU, GUID, HP, HTTP, HUD, IB, ID (IDs), IID, IME, INI, IP, LOD, MD5, MP, NN, RGB, RGBA,
  RPC, RTC, SP, TGA, UI, URL, UTF, UV, VB, XML.
- If the original is known to use another name, a comment on the declaration gives it:
  `class COMMON_API FLIDMaker  // retail: CFLIDMaker`.
- A rename changes declarations, definitions, uses and comments together.

Names that would collide:

- Classes in the namespace `Archetype` end in `Archetype` (`Archetype::CShipArchetype`).
- Game object classes of Server.dll have `Srv` after the `C` (`CSrvShip`).
- A type that a method of the same name would hide ends in `Info` (`ActivateCruiseInfo`).

Choose a name only when the code and its callers show the purpose. Until then, use a placeholder:

- field: its offset in the original, `Field_0x10`, with a comment on which code writes and reads it
- virtual function: its index in the interface, `Slot5`
- parameter: what the function does with it (`flags`, `offset`), or `unused` when nothing reads it

Padding bytes of a packet or file record are `Pad_0x10`. A value that is sent or stored but never read starts with `Unused` (`UnusedZero`, `UnusedFlag`).

These names do not follow the rules:

- names from Windows, DirectX, the standard library and third-party code, and names they require
  (`begin`, `QueryInterface`, `compare` in a traits class, an override of a library function)
- namespaces (`pub`), and COM and DACOM IDs (`IID_IGunHost`, `CLSID_GunConnection`)
- names looked up as text at runtime: `GetProcAddress`, scripts, ini keys, registry values

## Files

- A file is named after its main class without the `C` (`Ship.cpp` for `CShip`), or after its topic
  (`ObjectLookup.cpp`). An underscore in the class name stays (`HUD_Status.cpp`).
- A file name has no module prefix, because the folder states the module. If two modules have a
  class for the same thing, the file names differ (`Ship.cpp` in Common, `SrvShip.cpp` in Server).
- A header and its source file have the same base name.
- A header that several modules include is in `src/include/<Module>/`. It declares the exports of the
  DLL and each type shared between DLLs, once. A header that only its own module includes ends in
  `Internal`.
- Include a shared header by module and name (`"Common/Object.h"`), a header of the same folder by
  name, and another header of the module from the module's root (`"Space/HUD/HUDTarget.h"`). Do not
  reach `src/include` through `../`.
- A source file starts with a comment on what it holds. The last line names the original's binary
  and source file (`// Retail: freelancer.exe, Client\Space\GateTunnel.cpp.`) or says that there is
  none (`// Decomp-only: no retail counterpart.`).
- The order of source files in a project file is the order in which globals are initialised. Add a
  new file where it keeps that order, and do not sort the list.
- What only one source file uses is in an unnamed namespace. The line above says what the block
  holds (`// Constants local to this file.`), and the block closes with `} // namespace`.
- A variable shared between source files is declared `extern` in a header.
- An opening brace is on its own line, except in a one-line inline function in a class. Indentation
  is four spaces, no tabs.

## Comments

A comment says in the present tense what the code does not show: purpose, ownership, lifetime,
units, limits, side effects, the reason for an order or a surprising step. Leave out a comment that
repeats the code.

- **Header:** the purpose of each class, and of functions and members whose names are not enough.
- **Above a function in a source file:** what it does, if the name is not enough. The last line is
  the address of the original function in eight lower-case digits: `// Retail: 0x00501810`. It stays
  with the function through every rename and move. A function that is compiled into two DLLs has both
  addresses: `// Retail: 0x06bdc590 (RemoteServer), 0x06b3c370 (RemoteClient)`. New functions, headers
  and inline accessors have no address.
- **Inside a function:** a step, an order or a surprising behaviour.

Do not write how the code was reconstructed: no other addresses, vtable slots, assembly, compiler
details, dates, lists of callers or "as in the original". Offsets and sizes are only for packet and
file records and for interfaces to binaries that the decomp does not build.

Comments use the present names of the code. The original's names appear only after `// retail:` and
in sentences about the original. If a difference from the original is [recorded in the
docs](#fixes), the comment gives the ID or heading of the entry.

## Types and casts

- A conversion between numbers, or between an enum and a number, is `(float)x`. A cast to a pointer
  or reference is `static_cast`. `reinterpret_cast` and `const_cast` stay visible.
- `static_cast<float>(x)` is only for [exact results](#forms-that-give-the-same-result) where the
  comparison shows that `(float)x` rounds differently.
- Remove a cast by correcting the type of the member, argument or return value behind it. Replace
  `void*` and byte pointers when all code that uses the value agrees on the type. Take care with
  `const`, with ownership, and with a pointer to a class with several bases, which can change its
  value in a conversion.
- To read the bits of a value as another type, use `BitCast`, for a float result only if the bits are
  a normal float value. `BitCopy` stores bits and is exact for all of them
  (`src/include/Decomp/BitCast.h`).
- Yes/no values are `bool`, set with `true` and `false` and tested without a comparison
  (`if (m_Expanded)`). A value with a third state is an enum. Packet and file records keep the
  integer type of the format.
- An ID has the type of its kind, an `enum class` in `src/include/Common/IDTypes.h`, such as
  `StarSystemID`. The compiler refuses two swapped IDs, an ID of another kind and a plain number.
  - Hashes of nicknames, INI values, packets, save files, log lines and the plugin interface have the
    ID as a plain number. The code converts it there with a cast: `(StarSystemID)CreateID(nickname)`,
    `(unsigned int)systemID`. The compiler does not ask for the cast in the arguments of `printf`.
  - The value without an object is a constant of the type (`NO_SYSTEM_ID`).
  - The original has plain integers. `enum class` came with C++11 in 2011. The decomp uses it because
    the type needs no operators and compiles to the same instructions as `unsigned int`. A function
    returns a `struct` with a constructor through a hidden pointer.
- A parameter for flags has the enum of the flags as its type
  (`SetControlExclusion(ControlExclusion flags)`). An enum gets an `operator|` only when callers
  combine its enumerators (`StaticControlFlags`).
- A float has a float type, also in a packet or file record that is copied as bytes. A position,
  direction or size of three floats is a `Vector`, a colour a `ColorRGB`, unless the code walks the
  floats by index.
- A change to a type shared between DLLs changes all its users. The order of its virtual functions
  stays.
- Named members replace numeric offsets, byte counts, byte arrays and casts between record types.
- `static_assert` on `sizeof` and `offsetof` is only for packet records, file records and interfaces
  to binaries that the decomp does not build. All other layouts may change. Asserts on private
  members are in a nested `struct LayoutCheck`.

### Memory and constants

- Use the containers of the standard library, no hand-written containers or copy functions. Use a
  range-based `for` where the index is not needed.
- A pointer or reference that a function or local variable only reads through points to `const`
  (`IObjRW const* const target`), and a getter that changes nothing is a `const` method. `const`
  stays away where the object is changed or deleted, also through a pointer inside it:
  `PhySys::SetMass(CObject* object, float mass)`.
- A text of unknown length is a `std::string` or `std::wstring`. A fixed array stays in packet and file records, for calls to
  Windows, and for short texts such as the name of a control. The unbounded functions (`sprintf`, `strcpy`, `strcat`, `wcscpy`,
  `wcscat`, `vsprintf`) are not used.
- A member that no constructor sets has its initial value in the class: `SessionID Session = NO_SESSION_ID;`. Large arrays that
  are always filled before they are read stay without one, and a comment says so.
- `new` and `delete` replace raw allocation calls where type and count are known. Change an
  allocation and all its releases together, and keep the order of construction and destruction.
- Use `std::unique_ptr` only where the code does not already show who deletes an object: a member or
  container that owns objects, an object that one function creates and hands to another, a function
  with several exits. An object that is created in one place and deleted in one other place, such as
  the message store of `ChatInit` and `ChatShutdown`, keeps `new` and `delete`.
  - The original has no `unique_ptr`. The type came with C++11 in 2011, and the game is from 2003.
    The decomp is built as C++17 and uses it because the declaration then names the owner and every
    path deletes the object.
  - The object is deleted at the same point as before. A `reset()` replaces a `delete` in the middle
    of a function.
- A named constant or enumerator replaces a number whose meaning is certain. Width and sign stay.
  Values of different kinds are not in one enum.
- A value that means "none" has one constant per kind of value (`NO_AFFILIATION`,
  `NO_BASE_DB_HANDLE`, `NO_FILE_HANDLE`). Do not use it for the same bits with another meaning.
- A string resource ID is an enumerator of `StringID` (`src/include/Resources/StringIDs.h`), with the
  original text beside it.
- The result codes of a function family are one enum in its header (`PubResult` in `Pub.h`,
  `ObjResult` in `IObjInspectImpl.h`), and the functions return `int`. A code with several meanings
  stays a number that the comment of the function explains.
- Pi and the degree factors are in `src/include/Math/Math3D.h` (`PI_FLOAT`, `PI_DOUBLE`,
  `DEGREES_TO_RADIANS_FLOAT`). Define local constants from them. An exact calculation that uses pi
  rounded to float keeps the float constant, also inside a double expression.

## Classes and functions

A function that works on the data of one class is a member of that class. Only callbacks stay free
functions with the object as an argument.

- A **class with behaviour** has private data, or protected data if derived classes use it on their
  own object. Other code calls its public functions.
- A **data record** has only public fields, which other code reads and writes: descriptions,
  parameter blocks, packet and file records, math types. It may have functions.

A member that other code only reads and writes is a public field without a getter and setter. These
functions stay:

- an accessor that the original has
- a setter that also checks, limits, converts or updates something. Because of these effects it
  replaces a direct write only where the original calls it.
- an operation that selects the constant or mask itself:
  `void ShowAndActivate() { Flags = (unsigned char)(Flags | WIN3D_ACTIVE | WIN3D_VISIBLE); }`
- the const and non-const getter of a member that is a class with private data (`GetEquipManager`)
- functions for a pointer that the class owns

Simple accessors are inline in the class.

### Unused code

- Remove members and code that only the original needs: a value that is stored or computed but never
  read, a repeated call without a side effect, code that can never run. Keep side effects of the
  removed code, and leave no comment about the removal. A comment stays only for a feature that
  someone could still switch on.
- Keep working code that makes sense in its module, even without a caller: a complete feature, a
  library helper, an exported getter, a [developer switch](developer_switches.md).
- Keep all fields of packet records, file records and raw memory layouts.

### Control flow and long functions

Use an early exit (`return`, `continue`, `break`) when the rest of a function or loop is one `if`
block without `else`:

```cpp
        if (equip->GetType() != EQUIP_TYPE_THRUSTER)
            continue;
        if (!equip->IsFunctioning())
            continue;
```

Invert a comparison of integers or pointers by its operator and any other condition with `!(...)`,
because for NaN `a >= b` is not the same as `!(a < b)`. Do not use an early exit if it destroys an
object of the block later than before.

Repeated blocks and clear steps of a long function become named helpers with few arguments: private
methods if they work on class data, otherwise functions in the unnamed namespace. The order of
execution stays. A long list of similar lines, such as an ini reader, stays in one piece.

### Shared helpers

| Task | Use |
|---|---|
| Test or cast the class of a `CObject` | `IsObjectClass`, `ObjectCast<T>` |
| Get the object that a watcher holds | `WatchedObject` |
| Set an identity matrix or transform | `MatrixSetIdentity`, `TransformSetIdentity` |
| Set a vector or matrix from constants | one braced assignment: `pos = {0.0f, 0.0f, 0.0f};` |
| Read a text that can be null | `TextOrEmpty` |
| Write a text into a fixed array | `CopyToBuffer`, `AppendToBuffer`, `FormatToBuffer` (`src/include/Decomp/TextBuffer.h`). They cut a text that is too long |
| Show, hide, enable or disable a control | `Show`, `Hide`, `Enable`, `Disable` of `CWinControl` |
| Create a control | the short factories of `CWinControl`, with named flags and defaults (`WIRE_FLAGS_NONE`, `NO_TOOL_TIP`) |
| Name an ID in a log message | `FormatLogID` or `IDString::GetLogString`, with `__FILE__` and `__LINE__` of the call |
| Make an ID from a nickname | `CreateNicknameID` when loading game data, otherwise `CreateID` |

## Fixes

Before you fix a bug, check the original code and the game data, because other parts of the game can
depend on the behaviour. Commit each fix separately from cleanup.

- A fix without a gameplay trade-off is always active: crashes, hangs, broken effects, interface and
  server bugs.
- A fix that changes game balance, AI or artwork that was hidden before gets a `Bool` key in
  `[Fixes]`, off unless Freelancer: HD Edition has the fix. The code tests it with an ordinary `if`
  and keeps the original behaviour in the other branch.
- A check for a null pointer, a failed allocation or an invalid count has a comment on the failure.
  It needs no entry of its own in the docs.

Record a change in behaviour in one of these pages, but not a change that affects only the source or
the compiled code.

- [retail_bugs_fixed.md](retail_bugs_fixed.md): a fixed bug that a player, server operator or modder can
  see: what goes wrong, what happens now, and when it occurs. For any other fix, a comment at the
  function is enough.
- [retail_bugs_kept.md](retail_bugs_kept.md): a bug that the decomp keeps, with the reason
- [deviations.md](deviations.md): any other difference, also a different default or an omitted part

## Settings keys

A fixed value of the original (a distance, speed, time or limit) that players, server operators or
modders want to change becomes a key of `decomp_extended.ini`.
[ini/decomp_extended.md](ini/decomp_extended.md) lists all keys, and
`src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp` is an example of the code.

- Declare the keys in a table in the unnamed namespace of the file that reads them, and register the
  table with a `Registration` object. `src/include/Common/DecompExtended.h` has the key types and
  limits.
- The variable starts with the default of the key.
- The default is the value of Freelancer: HD Edition if the mod has the setting, otherwise the value
  of the original. A value that client and server must agree on is `SIDE_MUST_MATCH` and always has
  the original's value as default, so that decomp and original programs can play together.
- Sections are capitalised words (`[AntiCheat]`). Keys are lower case with underscores and say what
  the value is (`history_lines`), or in `[Fixes]` what is corrected (`npc_loot_preference`).
- The unit is the one used in the file. A distance that the code compares squared is a plain distance
  in the file (`Squared`).
- The description is the text of the reference page. It says in plain sentences what the value does
  and what a player notices, and for a fix also what the original does.
- After a change to a key, run `python tools/decomp_extended/generate.py`. It writes the reference
  page, the template `bin/decomp_extended.ini` and the list of names for the loader. `--check` only
  tests whether they are up to date.
- The engine DLLs do not link Common.dll, which reads the file. Their keys are in
  `src/Freelancer/Client/Core/EngineSettings.cpp`, which passes each value to a setter that the DLL
  exports (`src/include/Decomp/EngineSettings.h`).

## Third-party code

IVP, qhull and zlib (`src/ThirdParty`) and Lua (the `lua32` folders in `src/Engine`) keep their own
names and formatting. Describe a change to a library or its replacement in
[third_party.md](third_party.md), for Direct3D in [the RP9
guide](architecture/d3d8-to-d3d9-pipeline-rp9.md) and for the C runtime in
[crt_compat.md](crt_compat.md).
