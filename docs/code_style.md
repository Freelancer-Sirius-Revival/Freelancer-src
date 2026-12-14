# Code style

This page describes how the decomp's source code is written and how it is changed. The
decomp is this project's code, rebuilt function by function from the original game; "the
original" is the game as shipped, version 1.1. The rules hold for the whole tree except the
source of other parties kept in it (the physics library IVP, Lua, zlib, qhull), which keeps its
own names and form.

## Behaviour every change keeps

A change to the code keeps what the game does. These stay exact:

- the bytes written to packets and files;
- floating-point results that feed an integer conversion, a comparison, the physics state, a
  packet or a file;
- the order of calls and writes that other code can observe;
- when objects are created and destroyed;
- gameplay values, the economy, AI and physics.

A cleanup changes the form of the code and nothing else. A bug found during a cleanup stays as
it is in that change; its fix is a change of its own (see [Fixes](#fixes)).

### Forms that give the same result

Where two forms give the same result, the code uses the more readable one, also where the
compiled code then differs from the original's or from the previous build's: other registers,
another stack layout, another order of basic blocks, a helper inlined or called, stores of
independent values in another order, a test of a pointer that cannot be null, a call of another
virtual function that has the same single implementation. Comparing the compiled functions
before and after a change finds unintended differences; each difference is read and explained,
and a difference alone is no reason to undo a change.

The original's machine code calls `CClientEquippedObj::FireWeapons` by its address. No class of
the object overrides the function, so the decomp writes an ordinary virtual call
(`src/Freelancer/Client/Space/Cameras/GameCam.cpp`):

```cpp
            firing->FireWeapons(nullptr, 0, &aim,
                                (int)GetPlayerConnectionID());
```

A qualified call `object->Class::Method(...)` remains only where it selects another function
than virtual dispatch would, as in an override that calls its base
(`FirstPersonCamera.cpp`):

```cpp
    CGameCamera::DrawScene(layerFlags, param2);
```

Floating-point code is written in plain C++. Where an exact plain form exists, it is used.
Where a result is only ever used as a float (a camera path, an interpolation, a colour, a
volume) and exactness would need inline assembly, a small difference in the last bits is
accepted; each such place is listed in [deviations.md](deviations.md) with the largest
difference measured.

## Names

One convention holds for every name the decomp's source declares, including names the
original's source spelled differently and names that a DLL exports. All modules are built
from this source together, so an exported name changes on both sides at once.

1. **Classes and records.** A record with a virtual function or a polymorphic base is a class
   and is named `C` and a capitalised name (`CShip`, `CDPClient`). Every other record has a
   capitalised name without prefix, also when it has constructors, a destructor or methods
   (`EquipDesc`, `INIReader`, `FixedString`, `LoginInfo`). Interfaces start with `I`
   (`IServerImpl`). Enum types have a capitalised name (`DestroyType`). A function-pointer
   typedef ends in `Fn` (`GetClientInterfaceFn`). A template type parameter ends in `Type`
   (`PacketType`); single letters stay.
2. **Functions and methods**: capitalised words (`GetShip`, `HandleClientLogout`). A name that
   starts with a module tag keeps the tag and its underscore (`Movie_IsPlaying`,
   `DACOM_Acquire`); other underscores are left out.
3. **Data members.** A private or protected member is named `m_` and a capitalised name
   (`m_Server`). A public field has no prefix and starts with a capital letter, each word
   capitalised (`AccountName`, `ShipID`). One-letter fields and the fields of math types stay in
   lower case (`Vector` has `x`, `y` and `z`). A field never takes the name of a type and is
   named for its role then (`Costume BaseCostume`); it never starts with `Get`, `Set`, `Is` or
   `Has`. In a member function no parameter or local has the name of a member or field. A static
   member and a variable that only its own source file sees (in an unnamed namespace or declared
   `static`) start with `s_` (`s_TheMaker`, `s_System`); a variable that other source files use
   through an `extern` declaration starts with `g_` (`g_Engine`).
4. **Constants and enumerators**: upper case with underscores (`NO_AFFILIATION`), also a
   constant declared inside a function. An enumerator of an unscoped enum starts with the words
   that name its group (`EQUIP_TYPE_NONE`, `CLASS_SHIP`, `PACKET_CHANNEL_COMMON`).
5. **Locals and parameters**: first word in lower case, later words capitalised (`maxPlayers`).
6. **No letters that state a type**: no `b` for booleans, no `p` for pointers, no `dw`, no `k`
   for constants, no `S` or `X` before a struct, no `F` or `G`.
7. **Abbreviations** keep their capitals inside a name (`GetShipID`, `s_FuseINIFiles`); at the
   start of a local or parameter they are lower case (`iniPath`). The
   abbreviations written in capitals: AABB, AI, ALE, ARGB, BPS, CD, CLSID, CPU, CRC, CSV, DA,
   DB, DDS, DP, FL, FX, GF, GPU, GUID, HP, HTTP, HUD, IB, ID (IDs), IID, IME, INI, IP, LOD, MD5,
   MP, NN, RGB, RGBA, RPC, RTC, SP, TGA, UI, URL, UTF, UV, VB, XML.
8. **Original symbol name.** Where the original's source is known to have used another name
   (from an exported symbol, a class name stored for run-time type information, or a text), a
   short `// retail:` comment on the declaration gives it.
9. **Comments follow the names.** A word in a comment that names a code entity is written with
   the entity's present name. The original's names appear only in `// retail:` comments and in
   sentences about the original.

`FLIDMaker` has no virtual function and so no `C`; its static member and its private members
follow rule 3, and the `// retail:` comments give the original's names
(`src/include/Common/FLIDMaker.h`):

```cpp
class COMMON_API FLIDMaker  // retail: CFLIDMaker
{
public:
    enum IDBits : unsigned int
    {
        ID_VALUE_MASK = 0x3fffffff
    };

    static FLIDMaker* __cdecl GetInstance();
    ...
    static FLIDMaker* s_TheMaker;  // retail: m_pTheMaker
    ...
private:
    FlidCRCState* m_CRCState;
    unsigned int m_NextDynamicID;
};
...
struct IDString  // retail: ID_String
{
public:
    unsigned int ID;
    ...
};
```

A file's own constants and variables, in its unnamed namespace
(`src/Freelancer/Client/Space/Environment/StarSys.cpp`), and a variable that several source
files share, declared in a header (`src/Freelancer/Client/NeuroNet/NNModal.h`):

```cpp
namespace
{
    char const* const STAR_SYS_FILE = "E:\\FL\\Scratch\\Source\\Client\\space\\StarSys.cpp";
    ...
    // The current system.
    Universe::ISystem const* s_System = nullptr;
```

```cpp
extern bool g_NNScreenUp;
```

A function, member or parameter gets a real name only when its purpose is known from the code
that writes it, the code that reads it and the original function. A member whose purpose is
not known keeps a placeholder made from its offset (`Field_0x10`), with a comment saying what
writes it and whether anything reads it. A rename covers the declaration, the definition, every
use and every comment in one change.

Three schemes keep apart names that the rules alone would make equal:

- the classes of the namespace `Archetype` end in `Archetype` (`Archetype::CShipArchetype`,
  beside Common's `CShip`);
- Server.dll's game object classes carry `Srv` after the `C` (`CSrvShip`);
- a type that a method of the same name would hide ends in `Info` (`ActivateCruiseInfo`).

Outside the convention:

- names declared by Windows, DirectX, the C++ standard library and the source of other parties,
  and the member names those interfaces require (`begin`, `size`, `QueryInterface`);
- names that outside code calls on a record of the decomp: the members of a traits class given
  to a library template (`compare` of `CaseInsensitiveCharTraits`) and an override of a virtual
  function of an outside class (`element_added` of `PhySys::CPhantom`);
- namespaces (`pub`, `Archetype`);
- COM and DACOM ids in COM's scheme (`IID_IGunAccount`, `CLSID_GunConnection`, `IID_IEngine`);
- names looked up as text at run time: a function found with `GetProcAddress`, a name bound to a
  script, an ini key, a registry value;
- placeholder names made from an offset (`Field_0x10`).

## Files

- A file is named after the class or record it mainly holds, without the `C` (`CShip` is in
  `Ship.h` and `Ship.cpp`), or after its topic in capitalised words (`ObjectLookup.cpp`).
  Abbreviations keep their capitals (`XMLReader.cpp`); a class name with an underscore keeps it
  (`HUD_Status.cpp`).
- The folder states the module; a file name has no module prefix. Where two modules have a class
  for the same thing, the class names and the file names differ (`Common/Objects/Ship.cpp`,
  `Server/Space/SrvShip.cpp`).
- A header and its source file have the same base name. A header that only its own module
  includes ends in `Internal` (`ObjectInternal.h`). A header that more than one module includes
  is under `src/include/<Module>/`; every class and function a DLL exports is declared there.
- Include lines name a shared header by module and name (`#include "Common/Object.h"`), a header
  of the file's own folder by its name alone, and a header of the own module in another folder
  from the module's root (`#include "Space/HUD/HUDTarget.h"`). No include reaches `src/include`
  through `../`.
- Every source file starts with a comment that says what the file holds. Its last line names
  the original's binary and source file, as the binary spells the path, or says that the file
  exists only in the decomp.
- In a project file, the order of the source files is the link order and the order in which
  globals with constructors are initialised. A new file is added where it keeps that order; the
  list is never sorted.
- Functions, constants, variables and types that only one source file uses are in an unnamed
  namespace in that file. The comment line directly above `namespace` says what the block holds
  (`// Constants local to this file.`, `// Variables local to this file.`,
  `// Types and helpers local to this file.` or `// Helpers local to this file.`), and the
  block closes with `} // namespace`.

The start of `src/Freelancer/Client/Space/Effects/GateTunnel.cpp`:

```cpp
// The jump gate tunnel: its spline curves, ini loader, per-frame update and draw.
//
// The classes are declared in GateTunnel.h.
//
// Retail: freelancer.exe, Client\Space\GateTunnel.cpp.

#include "GateTunnel.h"

#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Object.h"
```

## Comments

A comment says what the code does, or why it looks unusual: behaviour of the original kept on
purpose, a type or an order chosen for exact floating-point results, a difference from the
original, a known bug that is kept or fixed. Comments are short, in the present tense, one idea
per sentence. They say what the reader cannot see from the code: who owns an object and how
long it lives, units and ranges, whether a number counts bytes or elements, conditions, side
effects, and why an order matters. A comment that repeats the declaration or the code is left
out.

These do not belong in a comment: history and dates, how a fact was found or proved, addresses
of single instructions or data, member offsets, sizes of classes, virtual table slots,
instruction text, and compiler mechanics. Offsets and sizes are written only on packet and file
records and on records still handled as raw memory (see [Types and casts](#types-and-casts)).

- A header says what a class is for, what a function does where its name does not say it, and
  what a member holds. It contains no addresses.
- In a source file, the last line of the comment block directly above a function gives the
  address of the original function as `// Retail: 0x%08x`: the full virtual address, eight
  lower-case hex digits. This line links a function to the original and stays with it through
  every rename and move. A function with no counterpart in the original has no address line.
- Comments inside a body explain a step, an order or a kept behaviour of the original. They
  contain no addresses.

A long explanation goes into the comment above the function or into the module's page under
[re/](re/).

```cpp
// Retail: 0x00501810
double GateTunnelCurve::Sample(float t) const
{
    // Exactly t == 1 returns the last control value; anything else, NaN included, evaluates
    // segment int(count * t) at the fraction.
    int const count = (int)m_Coeffs.size();
```

## Types and casts

- A conversion between number types, or between an enum and a number, is written `(type)x`.
  Casts to pointers and references are `static_cast`; `reinterpret_cast` and `const_cast` stay
  as they are. A floating-point conversion keeps `static_cast` where the comparison of the
  compiled code shows that `(type)x` makes the compiler compute or store intermediate values
  differently (an extra rounding store, swapped operands of an x87 instruction).
- `void*` and byte pointers are replaced by the real type once every place that produces or uses
  the value agrees on it. A cast is removed by fixing the type of the member, argument or return
  value it works around. A changed type does not change who owns the object.
- Three things need care when a cast is removed: a pointer to a class with several base classes
  moves when it is converted, `const` must not be dropped, and reading a float's bits as an
  integer differs from converting its value.
- `BitCast` (`src/include/Decomp/BitCast.h`) reads the bits of a value as another type. Its float
  result can pass through the x87 unit, so it is used only for bits that are a float value.
  `BitCopy` stores bits into an existing object and is exact for every bit pattern.
- A member that holds a float has a float type, also in a packet or file record, as long as the
  record moves to and from the buffer or file as a byte copy and its layout and size stay the
  same. Three floats that are a position, a direction or a size are a `Vector`; three floats
  that are a colour are a `ColorRGB`. An array stays an array where the code walks it with an
  index.
- A type shared between DLLs is declared once, in a header under `src/include/`. All its users
  change together, and the order of its virtual functions stays.

Number conversions and a pointer cast in one function
(`src/Freelancer/Client/Space/Effects/GateTunnel.cpp`,
`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`):

```cpp
    double startSum = (double)t0 + m_Phase;
    ...
    float const start = (float)startSum;
```

```cpp
        CEThruster* const thruster = static_cast<CEThruster*>(equip);
```

A float conversion of a double sum that keeps `static_cast`, around an inner conversion written
`(double)` (`src/Freelancer/Client/Interface/UIPage/UIScroll.cpp`):

```cpp
        float const lead = static_cast<float>((double)thumb.x0 + SCROLL_THUMB_CAP);
```

### Size and offset asserts

Size and offset asserts (`static_assert` on `sizeof` and `offsetof`) exist for the records whose
bytes are fixed from outside the source (packet records, file records and records of an outside
interface) and for records that code still handles as raw memory. Every other record is free to
change its layout and has none. Handling a record as raw memory (numeric offsets from a base
pointer, literal byte counts, casts between record types, opaque byte arrays) is a defect: such
code is converted to named members, and the record's asserts go with the conversion.

A packet record with its offsets, its float fields typed as `Vector` and its asserts
(`src/include/RPC/IClientArgs.h`):

```cpp
struct PayloadServerSetDirective {
    unsigned int DirectiveKind;        // +0x00  ServerDirectiveKind (see above); never seeded
    ...
    Vector SplineP1;                 // +0x54  goto op+0x20 (SplineP1)
    Vector SplineP2;                 // +0x60  goto op+0x2c (SplineP2)
    Vector SplineP0;                 // +0x6c  goto op+0x38 (SplineP0)
    Vector SplineP3;                 // +0x78  goto op+0x44 (SplineP3)
    ...
};
...
static_assert(offsetof(PayloadServerSetDirective, SplineP3) == 0x78, "SETDIRECTIVE +0x78");
static_assert(sizeof(PayloadServerSetDirective) == 0x94, "SETDIRECTIVE payload 0x94");
```

## Functions and classes

### Member functions

A function that works on one class's data is a member function of that class and is called as
`object->Function(...)`, also where the original has it as a free function that takes the
object as its first argument. Only real callbacks keep the free form.

```cpp
        m_OwnerSystem->DamageObject(this, &damage);
```

(`src/Game/Server/Space/SrvGameObject.cpp`; `CStarSystem::DamageObject` is a member of the star
system.)

### Access

The decomp distinguishes two kinds of record:

- A **class** is a record with behaviour: its fields are used mostly inside its own member
  functions. Its data members are private, or protected where derived classes use them on their
  own object (writes in overrides and constructors, composite updates, address arithmetic), and
  are named `m_`. Other code, including a derived class working on another object, uses the
  public member functions.
- A **data record** carries data that other code reads and writes: descriptions, parameter
  blocks, packet and file payloads, math types, and classes whose members outside code uses as
  plain values. Its fields are public, without prefix, and it has no private data.

A member that outside code reads and writes as a plain value is a public field; it gets no
getter and setter that only read and store it. Member functions that stay:

- an accessor the original has, with a `// retail:` comment where its name differs;
- a setter that does more than store the value (it checks, clamps, converts or keeps a second
  member in step);
- a named operation that chooses a constant or a mask itself, for a member that outside code
  writes in a recurring pattern (`SetGroupMission`, `ShowAndActivate`);
- the const and non-const getter of the same name for a member that is itself a class with
  private data (`GetEquipManager`);
- the functions of a pointer the class owns and whose lifetime its member functions manage.

A trivial accessor is defined inline in the class body. A direct write becomes a call of a
function that does more than the write only where the original calls or inlines that function
at that place.

`CWin3D` keeps its flags in the public field `Flags`; its named operations set two bits in one
write (`src/Freelancer/Client/Interface/Win3D.h`):

```cpp
    bool HasFlag(Win3DFlags flag) const { return (Flags & flag) != 0; }
    ...
    void ShowAndActivate() { Flags = (unsigned char)(Flags | WIN3D_ACTIVE | WIN3D_VISIBLE); }
    void HideAndDeactivate() { Flags = (unsigned char)(Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE)); }
```

`CShip::SetThrottle` stays a function because it also switches the engine on
(`src/Game/Common/Objects/Ship.cpp`):

```cpp
void CShip::SetThrottle(float throttleValue)
{
    // Also activates an inactive engine.
    m_Throttle = throttleValue;

    CEquip* engineEquip = const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr && !engineEquip->IsActive())
    {
        engineEquip->Activate(true);
    }
}
```

Offset asserts that private members keep out of namespace scope go into a nested
`struct LayoutCheck`, declared in the class and defined after it. MSVC does not check access to
the members of an anonymous union; their uses from outside the class are found by search.

### Unused members and code

A data member that the original writes and nothing reads is removed. A one-line comment at its
place says what the original holds there; a call with an effect in the removed store stays as a
statement. Packet and file records, records still handled as raw memory and members with
exported accessors keep such members. A member that only spells out padding the compiler
inserts anyway is removed without a comment.

```cpp
    unsigned long m_Extra;
    // The original has a dword here that Initialize zeroes; nothing reads it.
    float m_Gain;
```

(`src/Engine/SoundStreamer/SoundStreamerInternal.h`)

Code of the original that nothing calls stays when it is a usable part of its class's interface
(a query, an accessor, a utility) or a feature that can be switched on
([developer_switches.md](developer_switches.md)). Code that can never run and offers nothing to
use is removed.

### Control flow

When the rest of a function or loop body is one `if` block without `else`, or the block is
followed only by a `return`, `continue` or `break`, the test is written as an early exit and the
block stays unindented. A comparison of integers or pointers is inverted by its operator, any
other condition as `!(...)`, so that the condition is still evaluated once and in the same
order; a floating-point `a >= b` is not the same as `!(a < b)` for NaN. The rewrite is not made
where an object of the block would be destroyed later than before.

```cpp
    for (EquipFXListNode* node = head->Next; node != head; node = node->Next)
    {
        CEquip* const equip = node->Wrapper->GetEquip();
        if (equip->GetType() != EQUIP_TYPE_THRUSTER)
            continue;
        if (!equip->IsFunctioning())
            continue;
        CEThruster* const thruster = static_cast<CEThruster*>(equip);
        if (!thruster->CouldThrust())
            continue;
```

(`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`)

### Steps and repeated blocks

A block that a function repeats, and a step that a comment of a long function names, is a
function of its own, named for what it does. A helper that only its own file uses is in the
file's unnamed namespace; a step that works on a class's data is a private member function. The
steps are called in the order the code ran them before.

```cpp
// Retail: 0x00428040
void TickClientSoundMixer(ICamera* camera, float deltaSeconds)
{
    // The ranked count is reset first.
    s_MixerRankedCount = 0;

    UpdateDuckingFade(deltaSeconds);
    UpdateMixerListener(camera);
    unsigned const maxVoices = MixerVoiceBudget();
    RankAudibleSources(deltaSeconds);
    SubmitRankedSources(maxVoices);
    StopFinishedSources();
}
```

(`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`; the six steps are in the file's
unnamed namespace.)

### Shared helpers

The shared helpers replace their long forms: `ObjectCast<T>` and `IsObjectClass` (`Object.h`)
for a class test of a `CObject`, `WatchedObject` (`IObjInspectImpl.h`) for the object a watcher
holds, `MatrixSetIdentity` and `TransformSetIdentity` (`Math3D.h`), `TextOrEmpty`
(`TextOrEmpty.h`) for a text that may be null, and the `Hide`, `Show`, `Disable` and `Enable`
members of `CWinControl` for a constant visibility or state. A vector or matrix set from
constants is one braced assignment (`pos = {0.0f, 0.0f, 0.0f};`); Common's physics and AI code
writes the components one by one where a braced assignment would change how intermediate values
are stored.

Window controls are created through the short forms of the `CWinControl` factories
(`src/Freelancer/Client/Interface/WinControl.h`). Their first argument is a flags value of the
control's kind (`STATIC_FLAG_...`, `BUTTON_FLAG_...`, `WIRE_FLAG_...`, or the kind's
`..._FLAGS_NONE`), and ids and switches that mean "none" or "default" are written with their
names (`NO_TEXT`, `NO_TOOL_TIP`, `NO_COMMAND`, `WIRE_EDGE_DEFAULT`, `TEXT_ANCHOR_TOP_LEFT`,
`RICH_TEXT_AUTO_SCROLLBAR`, `WIN_VERTICAL`) (`src/Freelancer/Client/NeuroNet/Dialogs/NNOfferDialog.cpp`):

```cpp
    CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                        "OfferDialogBackground", OFFER_DIALOG_BACKGROUND_MESH, &zero, nullptr,
                        &zero, &zero);
    ...
    m_AcceptButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "OfferDialogAcceptButton", OFFER_DIALOG_SELECT_SOUND, &acceptPosition,
        &buttonExtents, IDS_TIP_OFFER_ACCEPT, NO_COMMAND, WIRE_EDGE_DEFAULT);
```

## Memory and constants

- `new`, `new[]`, `delete` and `delete[]` replace raw allocation calls when the type and the
  number of objects are known; an allocation and every release of it change together. The order
  of initialisation, construction and destruction stays.
- A bare number is replaced by an existing enum or named constant when its meaning is certain,
  with its width and sign kept. Values of different kinds are not merged into one enum.
- A string resource id is an enumerator of `StringID` (`src/include/Resources/StringIDs.h`),
  which carries the original text. A new id gets an enumerator there.
- The result codes of a family of functions are an enumeration in the family's header:
  `PubResult` (`src/include/Server/Pub.h`) for the pub functions, `ObjResult`
  (`src/include/Common/IObjInspectImpl.h`) for the IObjInspect and IObjAffect methods. The
  functions keep returning `int`. A code gets a name where it means the same at every place of
  the family; a value with several meanings stays a number, explained by the function's comment.
- A value that means "none" has a named constant per domain, of the type and value of the
  literal it replaces: `NO_AFFILIATION` (`src/include/Common/Reputation.h`) for a reputation
  group, `NO_BASE_DB_HANDLE` (`src/include/Common/BaseProperties.h`) for a handle of Server's
  BaseDB, `NO_FILE_HANDLE` (`src/include/ReadFile/ReadFile.h`) for an IFileSystem handle. The
  same bits in another domain (a mask, a colour, a failure result) are not written with these
  names.
- Pi, its fractions and the degree factors are the shared constants of
  `src/include/Math/Math3D.h`, one per value and type (`PI_FLOAT`, `TWO_PI_FLOAT`,
  `HALF_PI_FLOAT`, `DEGREES_TO_RADIANS_FLOAT`, `RADIANS_TO_DEGREES_FLOAT`, `PI_DOUBLE`,
  `TWO_PI_DOUBLE`, `HALF_PI_DOUBLE`, `DEGREES_TO_RADIANS_DOUBLE`). Code that computes with pi
  rounded to float uses the float constant also inside a double expression. A local constant
  with a meaning of its own is defined from them.

Result codes of the pub family (`src/Game/Server/PubPhantom.cpp`), a handle compared with its
"none" value (`src/Engine/SoundStreamer/StreamingSound.cpp`) and an angle converted with the
shared factor (`src/Freelancer/Client/Common/CliArch.cpp`):

```cpp
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    if (!(size.x > 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
```

```cpp
    m_MapHandle = map;
    if (map == NO_FILE_HANDLE)
        return 0;
```

```cpp
        if (degrees > MAX_TURN_ANGLE_DEGREES)
            return MAX_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS_FLOAT;
        return degrees * DEGREES_TO_RADIANS_FLOAT;
```

## Fixes

The original has bugs. The decomp fixes some and keeps others:
[retail_bugs_fixed.md](retail_bugs_fixed.md) and [retail_bugs_kept.md](retail_bugs_kept.md)
list them, and [deviations.md](deviations.md) lists every other way the decomp behaves
differently. A difference only in source form or compiled code is listed nowhere.

- A fix is a change of its own, separate from any cleanup. The bug is first checked against the
  original's machine code and the stock game data; some apparent bugs are behaviour that other
  code depends on.
- A fix gets a row in retail_bugs_fixed.md with what the original does, what the decomp does and
  what a player can notice. A fix for a case that can almost never occur and that changes
  nothing observable gets at most a comment at its place.
- A guard against a null pointer, a failed allocation or an out-of-range count gets a comment at
  its place; deviations.md describes these guards as one group.
- A fix that alters vanilla gameplay balance, AI behaviour or stock art that was always hidden in
  the original gets a `Bool` key in the section `[Fixes]` of `decomp_extended.ini` (off by
  default; see [Settings keys](#settings-keys)). The code tests the key's variable with an
  ordinary `if`; the other branch is the original's behaviour, written as plain code. Fixes for
  crashes, hangs, broken effect pipelines, UI defects and server bugs with no gameplay trade-off
  are always on without a key ([deviations.md](deviations.md#fixes-always-on-and-opt-in)).
  The key's description says what the original does, what the fix does and what a player
  notices.

The opt-in fix for untinted nebula exclusion zone shells, declared and tested in
`src/Freelancer/Client/Space/Environment/NebulaEffect.cpp`:

```cpp
    bool s_FixNebulaShellUntinted = false;

    const DecompExtended::Key NEBULA_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "nebula_shell_untinted", &s_FixNebulaShellUntinted, false,
                             DecompExtended::SIDE_CLIENT,
                             "A nebula's exclusion zone shell without an exclusion_tint line "
                             "gets no colour in the original and is drawn black, so it does not "
                             "show. On, it is drawn untinted: inside the exclusion zones of five "
                             "Kusari nebulas (systems Ku02 and Ku04) whitish, mottled wisps "
                             "cover the view."),
    };

    DecompExtended::Registration s_NebulaFixKeysRegistration(NEBULA_FIX_KEYS);
```

```cpp
            // The tint of a section with no exclusion_tint line: black, which draws no
            // shell; white with [Fixes] nebula_shell_untinted, which draws it untinted.
            const float defaultTint = s_FixNebulaShellUntinted ? 1.0f : 0.0f;
```

## Settings keys

A value that the original keeps in its code (a distance, a speed, a time, a limit) and that
players, server owners or modders want to change becomes a key of `decomp_extended.ini`.
[ini/decomp_extended.md](ini/decomp_extended.md) lists every key.

- A key is declared in a table next to the code that reads it, in the file's unnamed namespace,
  and the table is registered by a `DecompExtended::Registration` object at file scope. The
  factories in `src/include/Common/DecompExtended.h` (`Float`, `Double`, `Int`, `Bool`, `Text`,
  `Colour`, `Enum`, `Flags`, `IntList`) take the section, the key name, the variable, the
  default, the side that reads the key, the unit where there is one, and a description;
  `Range`, `AtLeast` and `Squared` add limits and a conversion.
- The variable is a static (`s_`) or a global (`g_`) whose initial value is the key's default;
  registration logs a variable that holds another value. The code reads the variable where the
  original has the constant.
- A section name is capitalised words (`[Chat]`, `[AntiCheat]`). A key name is lower case with
  underscores and says what the value is (`history_lines`); a `[Fixes]` key names what the fix
  corrects (`nebula_shell_untinted`). The unit is the one the file is written in; a distance that the
  code compares squared is a plain distance in the file (`Squared`).
- The default is the original's value, except for the modern defaults that
  [deviations.md](deviations.md) lists. A value that both sides of a multiplayer game must agree
  on is declared `SIDE_MUST_MATCH` and keeps the original's value.
- The description is the text of the reference: what the value does and what a player notices,
  in plain sentences.
- After a key is added or renamed, `python tools/decomp_extended/generate.py` writes
  `docs/ini/decomp_extended.md`, the template `bin/decomp_extended.ini` and the name list
  `src/Game/Common/Core/DecompExtendedNames.inc` that the loader checks the file against;
  `--check` exits with 1 when one of them is out of date.
- The engine DLLs do not link Common.dll, which holds the loader. Their keys are declared in
  `freelancer.exe` (`src/Freelancer/Client/Core/EngineSettings.cpp`), and the DLL receives the
  value through a setter it exports (`src/include/Decomp/EngineSettings.h`).

A numeric key with a range (`src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp`):

```cpp
    int s_ChatHistoryLines = 127;
    ...
        DecompExtended::Int("Chat", "history_lines", &s_ChatHistoryLines, 127,
                          DecompExtended::SIDE_CLIENT, "messages",
                          "Number of chat messages the chat history keeps; a new message "
                          "replaces the oldest. Every entry is allocated at start-up, and the "
                          "store needs at least one.")
            .Range(1.0, 1024.0),
    ...
    DecompExtended::Registration s_ChatKeysRegistration(CHAT_KEYS);
```

## Libraries and system parts

The code rebuilds the original's mechanisms: its data structures, its calls through the module
interfaces and its order of steps. A function that names an address of the original follows
that function. Where the decomp uses another library or system part than the original, the
place is documented: the Direct3D 9 renderer in [re/rp9.md](re/rp9.md), the libraries of other
parties in [third_party.md](third_party.md), the C runtime in [crt_compat.md](crt_compat.md),
and the other differences in [deviations.md](deviations.md). A part of the original that the
decomp does not rebuild is listed in deviations.md as well.
