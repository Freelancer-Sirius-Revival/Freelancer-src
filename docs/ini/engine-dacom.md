# DACOM.INI / dacomsrv.ini: engine configuration

DACOM uses `DACOM.INI` on the client and `dacomsrv.ini` on the server to load DLLs and initialise engine components. **Edit the copies in `bin\`.** The build runs `src/copy_dev_ini.py` to generate the `bin_debug\` and `binasan\` copies, replacing absolute paths to `bin\` with the output directory.

**Startup paths**

* The client calls `DALib::Startup(window, nullptr)`. It looks for a readable `DACOM.INI` in the working directory, then beside `DALib.dll`.
* `FLServer.exe` calls `DALib::Startup(NULL, "DACOMsrv.ini")` relative to the working directory.
* `DALib::Startup` passes explicit paths directly to `SetINIConfig` and fails if the file cannot load.

Game data uses [freelancer.ini](freelancer-ini.md) and a [separate parser](parsers.md).

Source files: [DACOM.cpp](../../src/Engine/DACOM/DACOM.cpp), [INIParser.cpp](../../src/Engine/DACOM/INIParser.cpp), [DALib.cpp](../../src/Engine/DALib/DALib.cpp), and the code that reads each section (listed below). "Not validated" means the code applies no range or enumeration check to the value.

---

## 1. File grammar (`IProfileParser`, implemented in `dacom.dll`)

[`INILexer`](../../src/Engine/DACOM/INIParser.cpp) splits the file into tokens. [`INIDatabase::Parse`](../../src/Engine/DACOM/INIParser.cpp) groups them into sections that modules query through [`CProfileParserObject`](../../src/Engine/DACOM/INIParser.cpp).

**Tokens.**

* Space, tab and carriage return separate tokens and are otherwise ignored; a line feed ends a line.
* `;` starts a comment that runs to the end of the line (also after a value).
* `[`, `]`, `=` are single-character tokens. Any other run of characters up to one of ` \r\n\t[];=` is a "word". There is no quoting.
* The word `@include` (case-insensitive) is the include directive.

**Statements.**

* `[Name]` starts a section. Everything between `[` and `]` is read as words joined by single spaces (so `[ Libraries ]` is `Libraries`). Section names are compared case-insensitively. A header line whose first token after `[` is a comment (`[;Name]`) turns the rest of the line into a comment: **no new section starts and the following keys stay in the previous section.**
* The first `=` separates the key from the value. Additional equals signs belong to the value. On both sides, runs of spaces and tabs collapse to one space. Each side can hold about 1 KB.
* A line without `=` is a bare key with no value (the form used for the DLL names in `[Libraries]` and the component names in `[System]`, `[Engine]`, `[RenderManager]`).
* `@include <file>` reads another file at that point. Relative paths start in the directory containing the include directive. The parser skips a missing file without a message.
* A key before the first section header is skipped with an FDUMP warning (the original crashes). A stray `]`, `=` or an overlong word is skipped with a warning; a value or section name that does not end where it should ends the parse of that file with a warning (the original stops at a debug break).

**Lookup rules.**

* The parser sorts sections by name and keeps duplicates in parse order. `OpenSection` returns the **first** match, even if it comes from an earlier `@include`.
* `ReadLine(section, index, buffer, size)` returns one line by zero-based index as `key = value` or a bare key. Lines retain file order and duplicates.
* `GetString(section, key, buffer, size)` copies the **first** matching value and returns its length. Matching ignores case. Missing keys, bare keys and empty values (`Key =`) all return 0.

* `OpenSection` returns a section only when its flags argument is 3 (every caller passes 3).
* A second, private interface `IProfileParser2` (load from memory, enumerate sections and keys) exists inside `dacom.dll`; it is used only by `SetINIConfig` with flag 2 (the argument is then the INI text itself). The repository's `luaprofile.dll` is an alternative `IProfileParser` implementation (section 14).

### 1.1 The "numeric value" parser shared by the engine modules

The modules turn a value into a number with one routine (here called the **retail integer**). It is applied to the text returned by `GetString`:

1. Take the longest prefix made only of the characters `0123456789truefalsynoxTRUEFALSYNOX+-` and cut the text there (if the prefix is empty nothing is cut).
2. If the result equals (case-insensitive) `true` or `yes` the value is 1; `false` or `no` gives 0.
3. Otherwise, if the text contains `x` or `X`, it is parsed with `strtoul(text, 0, 16)` (so `0x10` is read as hexadecimal 16).
4. Otherwise it is parsed with the MSVCRT `atoi` (which wraps modulo 2^32 on overflow and returns 0 for text such as `Light`).

There is no floating-point syntax: a value such as `1.5` reads as 1. Where a D3D state is float-typed, the value must be given as the raw IEEE-754 bit pattern in hexadecimal (the built-in defaults, for example `0x3F800000` for 1.0, are written that way). The sound reverb keys use a separate float parser (section 9.2). Implementation: `ParseProfileUnsigned` and `ReadProfileUnsigned` in [ProfileValue.h](../../src/include/DACOM/ProfileValue.h).

---

## 2. Startup sequence and the sections that drive it

1. `DALib::Startup` loads the file (above) with `SetINIConfig(path, 0)`.
2. `CFCOManager::LoadConfiguration` ([DACOM.cpp](../../src/Engine/DACOM/DACOM.cpp)) reads `[DACOM]` and then loads the DLLs in `[Libraries]`. It runs once per process.
3. `DALib::Startup` creates the `SystemContainer`, which reads `[System]` and creates the listed components (section 5).
4. The engine (`EngBase`) reads `[Engine]`; the render manager (`RendComp`) reads `[RenderManager]` (sections 6, 7). Each component reads its own section when it initialises (sections 8 to 13).

The engine logs component failures and skips the affected component unless stated otherwise.

---

## 3. `[DACOM]`

Read by `CFCOManager::LoadConfiguration` ([DACOM.cpp](../../src/Engine/DACOM/DACOM.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DllPath` | path | none (empty: `SearchPath` uses its default order: exe directory, system directories, `PATH`) | Directory searched for the DLLs named in `[Libraries]`. An absolute value (first character `\` or `/`, or second character `:`) is used as is. Any other value is relative to the **directory of the executable**: leading `.\` (or `./`) segments are skipped and each leading `..\` (or `../`) climbs one directory, then the remainder is appended (`.\` gives the exe directory itself). A lone `.` gives the exe directory. Any other value that starts with `.`, such as `.x`, is a folder name. |
| `IgnoreDACOMEnv` | bool | false | When enabled, the `DACOM` environment variable does not replace `DllPath`. A value whose first four characters are `true` (case-insensitive, so `trueish` also counts) ignores the variable. A value that does not start with `false` and whose `atoi` is non-zero (for example `1`) also ignores it. Everything else, including `yes` and an empty value, leaves the variable active. |

The [`DACOM` environment variable](../../src/Engine/DACOM/DACOM.cpp) replaces `DllPath` unless `IgnoreDACOMEnv` is enabled.

---

## 4. `[Libraries]`

Loaded by `CFCOManager::LoadLibraries` ([DACOM.cpp](../../src/Engine/DACOM/DACOM.cpp)) and `AddLibrary`.

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| one DLL per line | bare word | none | Repeatable and ordered: the DLLs are loaded in file order, and the order is observable (a module's factories are registered from its `DllMain`; later sections create components by name from them). The first word of the line is the name; anything after the first blank, tab or `;` is cut. A name with spaces must be in double quotes. The name must include its extension (`ReadFile.dll`) because no default extension is added. It is resolved with `SearchPathA(DllPath, name)`: a bare name is searched in `DllPath`; a name given as an absolute path is used as is. The file in `bin\` lists bare names and sets `DllPath = .\`, which resolves to the executable's directory, so the DLLs built from `src/` are the ones loaded. A name that is not found logs "unable to find dll" and is skipped; a DLL that fails to load logs "unable to load dll" and is skipped. The component manager is considered initialised when at least one DLL loaded. Lines are read into a 260-byte buffer. |

If the section is missing the manager logs "[Libraries] group not found" and stays uninitialised (`SetINIConfig` still reports success, so `DALib::Startup` goes on without any library). **No fallback**: a name that cannot be resolved through `DllPath` is never looked up anywhere else.

---

## 5. `[System]`

Read by `CSystemContainer::LoadSystemComponents` ([SystemContainer.cpp](../../src/Engine/System/SystemContainer.cpp)).

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Name` or `Name = extra` | component name + optional text | none | One system component per line, in order; an absent section means no components. Each name is passed to `CreateInstance` as an aggregate description together with the optional text after `=`. A line that is empty or whose first character is `;` is skipped; the name is cut at the first blank or tab. The result of every line is logged as a notice (`OK` or `FAILED`); a failed component is dropped and the next line is still processed. After the last line all components are initialised (`Initialize`), and a component whose initialisation fails is removed. The line buffer is 256 characters. Names are the component names registered by the loaded libraries and are not validated. |

The component that is created reads the `extra` text. The only component documented here that uses it is the render pipeline `DirectX9` (RP9): `DirectX9 = MySection` makes RP9 read its settings from `[MySection]`; without it the section is `RenderPipeline` ([RP9.cpp](../../src/Engine/RP9/RP9.cpp)).

Component names used in the files shipped with the game and in `bin/DACOM.INI` (the original files name the Direct3D 8 pipeline `DirectX8`, the decomp's RP9 registers `DirectX9`): `DirectX9`, `TextureLibrary`, `MaterialLibrary`, `MaterialBatcher`, `SoundManager`, `SoundStreamer`, `Alchemy`, `VMeshLibrary`, `MaterialAnimation`, `FxRuntime`.

---

## 6. `[Engine]`

Read by `CEngineObject::LoadEngineComponents` ([EngineObject.cpp](../../src/Engine/EngBase/EngineObject.cpp)); line parser `ParseEngineProfileLine`.

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Name` or `Name = value` | component name + optional token | none | One engine sub-component per line, in order (`Animation`, `Hardpoint`, `Deformable`, `RenderManager`, `FLAppearance`, `VMeshWire` in the shipped files). The line is split on blanks and tabs: the first token is the name; a token `=` followed by one more token supplies the value passed to the component (only a single token, no spaces); a token starting with `;` ends the line. Each component is created by name and aggregated into the engine; a creation failure is logged and the line skipped. In a second pass every created component is initialised; one whose initialisation fails is removed again (warning). |

If `[Engine]` is missing the engine loads no sub-components and logs nothing. If the profile parser cannot be acquired, loading fails.

---

## 7. `[RenderManager]` and `[TriMesh]`

### 7.1 `[RenderManager]`

Read by `CRenderManager::LoadPlugins` ([RenderManager.cpp](../../src/Engine/RendComp/RenderManager.cpp)).

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `PluginName` | bare word | none | One render plug-in per line, created in the listed order (`VMesh`, `TriMesh`, `SphereMesh`). Lines beginning with `;` are skipped; the name is cut at the first blank, tab or `;`. The order is significant: the shipped file notes that `TriMesh` must come before `SphereMesh` because "subsystems attempt to create objects in order listed". A plug-in that cannot be created is skipped without a message. |

A missing section logs "[RenderManager] section not found!" and the manager fails to initialise.

### 7.2 `[TriMesh]`

Read by `CTriMeshPlugin::Initialize` ([TriMesh.cpp](../../src/Engine/RendComp/TriMesh.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Tristrips` | bool / retail integer | 1 | Non-zero keeps triangle-strip rendering enabled, 0 disables it. Value parsed as in 1.1. The key spelling in the code is `Tristrips`; the files in `bin\` write `tristrips` (matching is case-insensitive). |

---

## 8. `[RenderPipeline]` (RP9, the Direct3D 9 pipeline)

The section name is `RenderPipeline` unless `[System]` says `DirectX9 = OtherName` (section 5). The keys are those of the original RP8 (Direct3D 8) pipeline. All keys are read once in `CDirectX9::Startup` ([RP9.cpp](../../src/Engine/RP9/RP9.cpp)) with the retail integer parser (1.1) unless stated. The client starts the pipeline with `Pipeline->Startup(nullptr)`.

### 8.1 Device creation and flags

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DeviceId` | GUID text | `{00000000-0000-0000-0000-000000000000}` | **Not read.** The original reads the key and does not use the value. |
| `DeviceType` | string | `Hardware` | **Not read**, like `DeviceId`. |
| `DeviceTypeFallback` | int | 0 | **Not read**, like `DeviceId`. |
| `MGSDB` | path | empty | Hardware-quirk database (for example `FLConfigDatabase.txt`); up to 127 characters, used as written. An empty value skips the database. The file uses its own syntax, not INI. |
| `FPU_PRESERVE` | bool | 0 | Non-zero adds `D3DCREATE_FPU_PRESERVE` (0x2). |
| `MULTITHREADED` | bool | 0 | Non-zero adds `D3DCREATE_MULTITHREADED` (0x4). |
| `PUREDEVICE` | bool | 0 | Non-zero adds `D3DCREATE_PUREDEVICE` (0x10). |
| `SOFTWARE_VERTEXPROCESSING` | bool | 0 | Checked first: non-zero selects software vertex processing (0x20). |
| `MIXED_VERTEXPROCESSING` | bool | 0 | Checked only if the software key is 0: non-zero selects mixed (0x80). |
| `HARDWARE_VERTEXPROCESSING` | bool | 0 | Not read: **hardware processing (0x40) is chosen whenever neither of the two keys above is non-zero.** The vertex-processing keys are mutually exclusive in this priority order. |
| `LOCKABLE_BACKBUFFER` | bool | 0 | Non-zero creates the back buffer with `D3DPRESENTFLAG_LOCKABLE_BACKBUFFER` and without multisampling; `LockBuffer` fails without it. (The comment in the original `DACOM.INI` misspells it `LOCAKABLE_BACKBUFFER`; the misspelling is never read.) |
| `USE_SYSLOCK` | bool | 0 | 0 adds `D3DLOCK_NOSYSLOCK` to texture and buffer locks. |
| `HANDLE_SWAPLOSS` | bool | **1** | Non-zero: when `Present` and then `TestCooperativeLevel` return `D3DERR_DEVICELOST`, the pipeline re-creates its buffers. |

### 8.2 Pipeline properties (read for every entry, default applies when absent)

| Key (pipeline-state id) | Default | Key (pipeline-state id) | Default |
|---|---|---|---|
| `TEXTURE` (0) | 0x1 | `CLEAR_COLOR` (8) | 0x0 |
| `LIGHTING` (1) | 0x1 | `CLEAR_ZDEPTH` (9) | 0x3F800000 (1.0f bits) |
| `TEXTURE_LOD` (2) | 0x1 | `CLEAR_STENCIL` (10) | 0xFFFFFFFF |
| `TEXTURE_ALLOW_8BIT` (3) | 0x0 | `STATE_CACHE` (11) | 0x1 |
| `TEXTURE_ALLOW_32BIT` (4) | 0x1 | `BROKEN_MOD2X` (12) | 0x0 |
| `TEXTURE_ALLOW_DXT` (5) | 0x1 | `BROKEN_FLIP` (13) | 0x0 |
| `BROKEN_MULTITEXTURE` (6) | 0x1 | `VIEWSPACE_LIGHTS` (7) | 0x1 |

Each value is stored in the pipeline-state slot of that id. When `TEXTURE_ALLOW_8BIT`, `TEXTURE_ALLOW_32BIT` or `TEXTURE_ALLOW_DXT` is 0, the texture-format check rejects 8-bit palettised, 32-bit-per-pixel or DXT formats respectively.

### 8.3 Device ability overrides (honoured only when the key is present)

These keys override the capabilities derived from the Direct3D device caps (and from the MGSDB database). Each is read **only if the key exists** in the section; absent keys leave the detected value untouched. The value is a retail integer. Table and ability index: [RP9.cpp](../../src/Engine/RP9/RP9.cpp).

`DEVICE_GEOMETRY` (4), `TEXTURE_SQUARE_ONLY` (5), `TEXTURE_MAX_WIDTH` (6), `TEXTURE_MAX_HEIGHT` (7), `TEXTURE_CUBEMAPS` (8), `DEPTH_BIAS` (9), `FOG_VERTEX` (10), `FOG_PIXEL` (11), `FOG_RANGE` (12), `FOG_W` (13), `RASTER_ANTIALIASEDGES` (14), `DEVICE_SUPPORT_LEVEL` (15), `TEXTURE_TRILINEAR` (16), `DEVICE_BAD_MODE` (17), `DEVICE_BAD_4444` (18). Meaning of the numbers beyond "0 = off / non-zero = on or a limit" is not validated.

### 8.4 Direct3D render states (default applies when absent)

Every name below is read and applied as the initial value of the Direct3D render state of the same name; the value is the raw DWORD passed to the device (no validation; float-typed states take the float's bit pattern in hex). Defaults in parentheses.

`ZENABLE` (0x1), `FILLMODE` (0x3), `SHADEMODE` (0x2), `LINEPATTERN` (0x0), `ZWRITEENABLE` (0x1), `ALPHATESTENABLE` (0x0), `LASTPIXEL` (0x1), `SRCBLEND` (0x2), `DESTBLEND` (0x1), `CULLMODE` (0x1), `ZFUNC` (0x2), `ALPHAREF` (0x0), `ALPHAFUNC` (0x8), `DITHERENABLE` (0x0), `ALPHABLENDENABLE` (0x0), `FOGENABLE` (0x0), `SPECULARENABLE` (0x0), `ZVISIBLE` (0x1), `FOGCOLOR` (0x0), `FOGTABLEMODE` (0x1), `FOGSTART` (0x0), `FOGEND` (0x0), `FOGDENSITY` (0x0), `EDGEANTIALIAS` (0x0), `ZBIAS` (0x0), `RANGEFOGENABLE` (0x0), `STENCILENABLE` (0x0), `STENCILFAIL` (0x1), `STENCILZFAIL` (0x1), `STENCILPASS` (0x1), `STENCILFUNC` (0x8), `STENCILREF` (0xFFFFFFFF), `STENCILMASK` (0xFFFFFFFF), `STENCILWRITEMASK` (0xFFFFFFFF), `TEXTUREFACTOR` (0x0), `WRAP0` to `WRAP7` (0x0), `CLIPPING` (0x1), `LIGHTING` (0x0), `AMBIENT` (0x0), `FOGVERTEXMODE` (0x0), `COLORVERTEX` (0x0), `LOCALVIEWER` (0x0), `NORMALIZENORMALS` (0x0), `DIFFUSEMATERIALSOURCE` (0x1), `SPECULARMATERIALSOURCE` (0x2), `AMBIENTMATERIALSOURCE` (0x2), `EMISSIVEMATERIALSOURCE` (0x0), `VERTEXBLEND` (0x0), `CLIPPLANEENABLE` (0x0), `SOFTWAREVERTEXPROCESSING` (0x0), `POINTSIZE` (0x3F800000), `POINTSIZE_MIN` (0x3F800000), `POINTSPRITEENABLE` (0x0), `POINTSCALEENABLE` (0x0), `POINTSCALE_A` (0x3F800000), `POINTSCALE_B` (0x0), `POINTSCALE_C` (0x0), `MULTISAMPLEANTIALIAS` (0x1), `MULTISAMPLEMASK` (0xFFFFFFFF), `PATCHEDGESTYLE` (0x0), `PATCHSEGMENTS` (0x0), `DEBUGMONITORTOKEN` (0x0), `POINTSIZE_MAX` (0x3F800000), `INDEXEDVERTEXBLENDENABLE` (0x0), `COLORWRITEENABLE` (0xF), `TWEENFACTOR` (0x0), `BLENDOP` (0x1), `POSITIONORDER` (0x1), `NORMALORDER` (0x1).

Notes:

* `LIGHTING` is **read twice by name**: once as a pipeline property (8.2, default 1) and once as the render state (default 0). A single `LIGHTING =` line therefore sets both. `TEXTURE`, `TEXTURE_LOD` etc. are not render-state names and appear only once.
* Per-texture-stage states (`COLOROP`, `ALPHAOP`, `COLORARG1/2`, `ADDRESSU/V`, ...) have built-in defaults and are **not read from this file** (the stage maps are filled only with their defaults). The `[Graphics]` keys `texture_mag_filter`, `texture_min_filter` and `max_anisotropy` of [decomp_extended.ini](decomp_extended.md) set the default magnification and minification filters and the anisotropy of every stage.
* Keys that are listed in the original `DACOM.INI` as comments, for example `DEVICE_GAMMA`, are not read by this code.

### 8.5 `[TextureFormatClasses]` (optional)

Read by `CDirectX9::LoadFormatClasses`; the section is optional and not present in the file in `bin\`. It adjusts which pixel formats are tried, in order, for each texture class. Built-in classes are keyed by a four-character code: `DAOP`, `DAOT`, `DAA1`, `DAA4`, `DAA8`, `DXT1` to `DXT5`.

| Line | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `CLASS = fmt, fmt, ...` | text line, repeatable | built-in lists | The first four bytes of the left-hand token are the class key (any four characters; short tokens read stale bytes). The right-hand side is a comma-separated candidate list; each candidate is `bits:red:green:blue:alpha` (five integers, `sscanf "%d:%d:%d:%d:%d"`). Candidates that match no known pixel format are dropped. A line for an existing class **replaces** its candidate list. `;` starts a comment. |
| `clear` | bare line | n/a | A line starting with `cle` (the code compares only the first three characters, case-insensitive) empties the whole catalogue, including the built-in classes. |

---

## 9. `[SoundManager]` and `[AudioProperties]`

Read in `CSoundManager::StartupDevice` ([SoundManager.cpp](../../src/Engine/SoundManager/SoundManager.cpp)). `DALib::Startup` passes `SOUND_FLAG_HW2D | SOUND_FLAG_HW3D | SOUND_FLAG_RIGHT_HANDED | SOUND_FLAG_ALG_LIGHT` (0x113) to `StartupDevice`, so the defaults below enable 2D and 3D hardware, select the `LIGHT` software algorithm and use right-handed coordinates. `useEAX`, `createAll2DInSoftware` and `useNoHW` start disabled. Integer keys use the retail integer parser (1.1).

### 9.1 `[SoundManager]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `deviceID` | GUID text | `{00000000-0000-0000-0000-000000000000}` | DirectSound device GUID in braces (at most 39 characters). The all-zero GUID selects the default device. A text that ends too early logs a warning and selects the default device. The digits are not checked. |
| `3D_SW_Algorithm` | enum | `LIGHT` | `FULL`, `LIGHT`, `BASIC`, `USER`, `NONE` (case-insensitive). `FULL`, `LIGHT` and `BASIC` select the DirectSound 3D algorithms HRTF-full, HRTF-light and no-virtualisation; `USER` selects the null algorithm GUID; `NONE` also uses the null GUID and changes the DirectSound3D creation flags (clears 0x10, sets 0x40). Any other text clears the algorithm bits and selects none. |
| `useNoHW` | bool | 0 | Non-zero forces both hardware buffer kinds off (clears `use2DHW` and `use3DHW` before they are read, so they then default to 0). |
| `rightHandedCoordinates` | bool | 1 | Right-handed coordinate system; when set the manager also uses a coordinate scale of -1. |
| `createAll2DInSoftware` | bool | 0 | Create every 2D sound as a software buffer. |
| `speakerConfiguration` | int | not applied | Applied after the device is created **only if the key is present with a non-empty value**. The comment in the original file lists `HEADPHONES 1, STEREO 2, QUAD 7, SURROUND 8` (the DirectSound speaker configuration values). Not validated. |
| `maxSoundChannels` | int | 0 (automatic) | Maximum simultaneous sounds. 0 means "derive from the hardware": the larger of the free hardware 3D and mixing buffers, but at least 8, and unchanged when the card reports none. |
| `use2DHW` | bool | 1 | Use hardware 2D buffers. |
| `use3DHW` | bool | 1 | Use hardware 3D buffers. |
| `ALLOW_HW_TO_SW` | bool | 0 | Allow a hardware sound to be re-created in software; effective only if `use2DHW` or `use3DHW` is on. |
| `ALLOW_SW_TO_HW` | bool | 0 | The reverse; same condition. |
| `FORCE_FREQ_CONTROL_TO_SW` | bool | 1 | Force frequency-controlled sounds into software buffers. |
| `NEVER_SET_START_POS` | bool | 0 | Never set the start position of a buffer. |
| `DISPLAY_EXTRA_DEBUG_INFO` | bool | 0 | Extra sound debug notices. |
| `max3DPan` | int | 100 (0x64) | Stored as the float `value * 100` (3D pan range). Not validated. |

### 9.2 `[AudioProperties]` (EAX reverb)

Float keys use a separate parser: the longest prefix of `0123456789eE.+-` is taken and converted with `atof`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `useEAX` | bool | 0 | Enable the EAX reverb flag. |
| `reverbBaseEnvironment` | int | 0 | EAX base environment preset. |
| `reverbMasterVolume` | float | 0.0 | Reverb master volume. |
| `reverbDecayTime` | float | 0.1 | Reverb decay time. |
| `reverbDamping` | float | 1.0 | Reverb damping. |
| `reverbMix` | float, stored as int | 0 | **Not read.** The original reads the key and does not use the value. |

None of the numeric ranges are validated.

---

## 10. `[Alchemy]` (particle effects)

Read by `ApplyAlchemyINIAndPools` ([AppearancePool.cpp](../../src/Engine/Alchemy/AppearancePool.cpp)) with the retail integer parser. The section is read when the Alchemy component starts and sizes the appearance pools.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `FxBasicAppearance.poolSize` | int | 1000 | Maximum live basic particles (each uses 4 vertices and 6 indices). Not validated; 0 allocates an empty pool. |
| `FxParticleAppearance.poolSize` | int | 1000 | Maximum live particle-effect objects ("generates effects, not particles"). |
| `FxRectAppearance.poolSize` | int | 1000 | Rectangle particles. |
| `FxPerpAppearance.poolSize` | int | 1000 | Perpendicular-quad particles. |
| `FxMeshAppearance.poolSize` | int | 1000 | Mesh appearances (the original comment: enough for all trade lane rings of a system). |
| `FxOrientedAppearance.poolSize` | int | 1000 | Oriented particles. |
| `FLDustAppearance.poolSize` | int | 1000 | Dust particles (custom appearance). |
| `FLBeamAppearance.poolSize` | int | 1000 | Beam segments (5 vertices and 24 indices each). |
| `Alchemy.useMaterialBatcher` | bool | 1 (not read) | The key is not read. The original reads it and discards the value. |

Comments in the original file mention `Alchemy.maxVertices` / `Alchemy.maxIndices`; the code does not read these keys.

---

## 11. `[Deformable]`

Read by `CDeformable::InitializeFromDescriptor` ([Deformable.cpp](../../src/Engine/Deformable2/Deformable.cpp)) with the retail integer parser.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DeformRate` | int | 0 | `N` gives a per-instance deformation rate of `1/N` as a float; 0 (or the key absent) gives rate 0. Each new instance then gets a random phase scaled by that rate. Not validated. |

---

## 12. Shading: `[MaterialBatcher]`, `[BatchedMaterials]`, `[MaterialMap]`, `[TextureLibrary]`, `[TextureFormatMaps]`

### 12.1 `[MaterialBatcher]`

Read by `CMaterialBatcher::StartupFromOuter` ([MaterialBatcher.cpp](../../src/Engine/Shading/MaterialBatcher.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `BufferSize` | int | 0x100000 (1 MiB) | Size in bytes of the batcher's scratch buffer. Not validated. |
| `Bin1SortOrder` | int | 2 | Sort mode of the second bin. Values 2 to 5 are processed; 6 and 7 print "sort order unimplemented" and draw nothing; 1 prints a warning ("sort state not well implemented"); any other value does nothing. |

### 12.2 `[BatchedMaterials]`

Read by `CMaterialBatcher::ParseBatchedMaterials`; repeatable lines, evaluated in file order.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Type` | regular expression | none | Repeatable. A material whose (remapped) type string matches the expression is created as a batched material. Key compared with `_stricmp`. |
| `Name` | regular expression | none | Repeatable. Same, matched against the lower-cased material name. |

Any other key is ignored. A line must contain `=`. The expression language is the small Henry-Spencer-style engine in `Shading/MaterialRegex.cpp` (see the shipped example `Type = .*OcOt`). The first rule that matches wins.

### 12.3 `[MaterialMap]`

Read by `CMaterialLibrary::ParseMaterialMap` ([MaterialLibrary.cpp](../../src/Engine/Shading/MaterialLibrary.cpp)). Each line is one rewrite rule; rules are inserted at the front of the list, so **later lines are evaluated first** ("put more specific last").

| Line form | Meaning |
|---|---|
| `TypePattern = NewType` | One `=`: a *type* rule. When the material's type string matches `TypePattern`, its type becomes `NewType`. |
| `name = NamePattern = NewType` | Two `=`: the word before the first `=` selects the kind. The selector `name` (case-insensitive) makes it a *name* rule (the pattern is matched against the material name); any other selector makes it a type rule. The pattern is the text between the first and last `=` (so a pattern cannot contain `=`). |

`NewType` is cut to 63 characters. Each rule logs an "Adding material map" notice. Example (synthetic): `name = ^glass_.* = SomeGlassMaterial`.

### 12.4 `[TextureLibrary]`

Read in the `CTextureLibrary` startup ([TextureLibrary.cpp](../../src/Engine/Shading/TextureLibrary.cpp)) with the retail integer parser. A comment in the original `DACOM.INI` states that the client's `PerfOptions.ini` overrides these settings (see [client-ui-config.md](client-ui-config.md)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `TEXTURE_LOD_LOAD` | int | 1 | Texture level-of-detail load mode (generic slot 0). |
| `TEXTURE_LOD_LOAD_MIN` | int | 0 | Smallest LOD edge to load (generic slot 4), for example 128. |

### 12.5 `[TextureFormatMaps]` (optional)

Read by `FormatMapLoadFromParser`; not present in the file in `bin\`. The library first installs eight built-in rows, then appends one row per line. A line with a key beginning `cle` (three characters compared) empties the table, built-in rows included.

| Line | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `f0:f1:f2:f3:f4:f5 = FOUR` | text line, repeatable | built-in rows | Left of `=`: six fields separated by blanks or `:`; each is a non-negative integer or `*` (match anything). Fields 0 to 3 are compared with the source format's bits per pixel, red bits, green bits and blue bits; fields 4 and 5 are both compared with its alpha bits. Right of `=`: the first four characters are the FourCC of the target format class (for example `DAOP`, `DAA1`, `DAA4`, `DAA8`, `DAOT`); it must be a known format FourCC, otherwise the row maps to "no format". `;` starts a comment. Rows are tried in order, the first match wins; DXT source formats map to themselves. A line with an empty right-hand side is ignored. |

---

## 13. `dacomsrv.ini` (server)

The [server configuration](../../bin/dacomsrv.ini) uses the same syntax as the client file. Excerpt:

```ini
@include FL_Dev.ini

[DACOM]
IgnoreDACOMEnv = true
DllPath = .\

[Libraries]
readfile.dll
engbase.dll
x86math.dll
rendcomp.dll
system.dll
Thorn.dll
RP9.dll
shading.dll

[System]
DirectX9
MaterialLibrary
TextureLibrary
```

The repository omits `FL_Dev.ini`, so DACOM skips the include. The original server also loaded `DebugLib.dll` between `Thorn.dll` and `RP9.dll`. The decomp [does not build that library](../deviations.md#components-not-built).

---

## 14. `luaprofile.dll` (alternative `IProfileParser`)

[`luaprofile.dll`](../../src/Engine/LuaProfile/LuaProfile.cpp) exposes Lua 3.2 globals through `IProfileParser` under the component name `ILua`. The stock game never creates this component, and `bin/DACOM.INI` leaves the DLL out of `[Libraries]`.

* `LoadFile(path, 0)` runs the file with `lua_dofile`.
* `OpenSection(name, 3)` opens a global Lua table. `$` selects the globals themselves.
* `ReadLine` enumerates string and number entries. `GetString(section, key)` returns an entry as text.

---

## 15. Dev `bin\DACOM.INI` against the code

[The development configuration](../../bin/DACOM.INI) uses the defaults in this reference for omitted keys.

* `[RenderPipeline]` sets `HANDLE_SWAPLOSS = false`, overriding the default of 1. `USE_SYSLOCK = false` and `HARDWARE_VERTEXPROCESSING = true` have the same effect as the defaults.
* `[Alchemy]` changes seven of the eight default pool sizes. `FxBasicAppearance.poolSize` stays at 1000 and `FxOrientedAppearance.poolSize = 0` disables its pool.
* Uncommenting `DEVICE_GAMMA`, `LOCAKABLE_BACKBUFFER` (spelled this way in the original file), `Alchemy.maxVertices` or `Alchemy.maxIndices` has no effect.
* If no loaded library registers a component listed under `[System]`, the manager logs `FAILED` and skips that component.

The client reads `PerfOptions.ini`, `freelancer.ini` and the game data separately. Keep `JFLP.dll` and `HudShift.dll` out of `[Libraries]` in `bin/DACOM.INI` because both patch fixed addresses in the original binaries.

## See also

* [parsers.md](parsers.md): the two parsers (`IProfileParser` here, `INIReader` for game data).
* [freelancer-ini.md](freelancer-ini.md): `freelancer.ini`, whose `[Freelancer]` data path is the root of all game data.
* [client-audio-misc.md](client-audio-misc.md), [client-world-fx.md](client-world-fx.md), [server.md](server.md).
