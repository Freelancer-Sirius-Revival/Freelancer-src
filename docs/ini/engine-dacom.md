# DACOM.INI / dacomsrv.ini: engine configuration

DACOM uses `DACOM.INI` on the client and `dacomsrv.ini` on the server to load DLLs and initialise engine components. In a game installation both files are in `EXE\`. **In the repository, edit the copies in `bin\`.** The build runs `src/copy_dev_ini.py` to generate the `bin_debug\` and `binasan\` copies, replacing absolute paths to `bin\` with the output directory.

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
* `GetString(section, key, buffer, size)` copies the **first** matching value and returns its length. Matching ignores case. Missing keys, bare keys and empty values (`Key =`) all return 0, and the module uses the default of the key.

### 1.1 The "numeric value" parser shared by the engine modules

The modules turn a value into a number with one routine (here called the **INI integer**). It is applied to the text returned by `GetString`:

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
| `DllPath` | path | none (empty: `SearchPath` uses its default order: exe directory, system directories, `PATH`) | Folder that is searched for the DLLs named in `[Libraries]`. A path that starts with `\`, `/` or a drive letter is used as it is. Any other path is relative to the **folder of the EXE**: `.\` or `.` is that folder, and each leading `..\` goes up one folder. `/` works like `\`. A name that only starts with a dot, such as `.x`, is a folder name. |
| `IgnoreDACOMEnv` | bool | false | `true`: environment variable `DACOM` does not replace `DllPath`. `false`: it replaces `DllPath` if it is set. Write `true` or `1` to ignore the variable, because `yes` and an empty value count as `false`. |

The [`DACOM` environment variable](../../src/Engine/DACOM/DACOM.cpp) replaces `DllPath` unless `IgnoreDACOMEnv` is enabled.

---

## 4. `[Libraries]`

Loaded by `CFCOManager::LoadLibraries` ([DACOM.cpp](../../src/Engine/DACOM/DACOM.cpp)) and `AddLibrary`.

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| one DLL per line | bare word | none | DLL that is loaded at start. Repeatable, one DLL per line. DLLs are loaded in file order, and the order matters because later sections create components from DLLs that are already loaded. Write the name with its extension (`ReadFile.dll`), because none is added. A name with spaces needs double quotes. Text after the name is ignored. Bare name is searched in `DllPath`, an absolute path is used as it is. File in `bin\` sets `DllPath = .\`, so the DLLs of the decomp beside the EXE are loaded. Missing DLL logs "unable to find dll", a DLL that fails to load logs "unable to load dll". Both are skipped. Line can have up to 259 characters. |

If the section is missing the manager logs "[Libraries] group not found" and stays uninitialised (`SetINIConfig` still reports success, so `DALib::Startup` goes on without any library). **No fallback**: a name that cannot be resolved through `DllPath` is never looked up anywhere else.

---

## 5. `[System]`

Read by `CSystemContainer::LoadSystemComponents` ([SystemContainer.cpp](../../src/Engine/System/SystemContainer.cpp)).

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Name` or `Name = extra` | component name + optional text | none | System component that is created at start, one per line in file order. Its name must be registered by a loaded DLL. Optional text after `=` is passed to the component. `OK` or `FAILED` is logged for each line. A component that cannot be created or initialised is left out, and the next line is processed. Empty lines and lines that start with `;` are skipped. Line can have up to 255 characters. Without this section there are no components. |

The component that is created reads the `extra` text. The only component documented here that uses it is the render pipeline `DirectX9` (RP9): `DirectX9 = MySection` makes RP9 read its settings from `[MySection]`; without it the section is `RenderPipeline` ([RP9.cpp](../../src/Engine/RP9/RP9.cpp)).

Component names used in the files shipped with the game and in `bin/DACOM.INI` (the original files name the Direct3D 8 pipeline `DirectX8`, the decomp's RP9 registers `DirectX9`): `DirectX9`, `TextureLibrary`, `MaterialLibrary`, `MaterialBatcher`, `SoundManager`, `SoundStreamer`, `Alchemy`, `VMeshLibrary`, `MaterialAnimation`, `FxRuntime`.

---

## 6. `[Engine]`

Read by `CEngineObject::LoadEngineComponents` ([EngineObject.cpp](../../src/Engine/EngBase/EngineObject.cpp)); line parser `ParseEngineProfileLine`.

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Name` or `Name = value` | component name + optional token | none | Engine component that is created at start, one per line in file order (`Animation`, `Hardpoint`, `Deformable`, `RenderManager`, `FLAppearance`, `VMeshWire` in the files of the game). `= <word>` after the name passes one word without spaces to the component. `;` starts a comment. A component that cannot be created or initialised is left out and logged. |

If `[Engine]` is missing the engine loads no sub-components and logs nothing. If the profile parser cannot be acquired, loading fails.

---

## 7. `[RenderManager]` and `[TriMesh]`

### 7.1 `[RenderManager]`

Read by `CRenderManager::LoadPlugins` ([RenderManager.cpp](../../src/Engine/RendComp/RenderManager.cpp)).

| Entry | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `PluginName` | bare word | none | Render plug-in that is created at start, one per line in file order (`VMesh`, `TriMesh`, `SphereMesh`). `TriMesh` must come before `SphereMesh`, because objects are created by the first plug-in that can do it. `;` starts a comment. Plug-in that cannot be created is skipped without a message. |

A missing section logs "[RenderManager] section not found!" and the manager fails to initialise.

### 7.2 `[TriMesh]`

Read by `CTriMeshPlugin::Initialize` ([TriMesh.cpp](../../src/Engine/RendComp/TriMesh.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Tristrips` | bool / INI integer | 1 | Models are drawn with the triangle strips of their files. `0`: strips are converted to triangle lists when a model is loaded. Upper and lower case do not matter in the key name. Section 1.1 describes the number format. |

---

## 8. `[RenderPipeline]` (RP9, the Direct3D 9 pipeline)

The section name is `RenderPipeline` unless `[System]` says `DirectX9 = OtherName` (section 5). The keys are those of the original RP8 (Direct3D 8) pipeline. All keys are read once in `CDirectX9::Startup` ([RP9.cpp](../../src/Engine/RP9/RP9.cpp)) with the INI integer parser (1.1) unless stated. The client starts the pipeline with `Pipeline->Startup(nullptr)`.

### 8.1 Device creation and flags

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DeviceId` | GUID text | `{00000000-0000-0000-0000-000000000000}` | **Not read.** The original reads this key and does not use its value. |
| `DeviceType` | string | `Hardware` | **Not read**, like `DeviceId`. |
| `DeviceTypeFallback` | int | 0 | **Not read**, like `DeviceId`. |
| `MGSDB` | path | empty | Path of a file with workarounds for certain graphics cards (for example `FLConfigDatabase.txt`). Without a value no workarounds are used. This file has its own syntax, not INI. |
| `FPU_PRESERVE` | bool | 0 | Not 0: Direct3D does not change the precision of the floating-point unit (`D3DCREATE_FPU_PRESERVE`). |
| `MULTITHREADED` | bool | 0 | Not 0: several threads can call Direct3D (`D3DCREATE_MULTITHREADED`). |
| `PUREDEVICE` | bool | 0 | Not 0: Direct3D creates a pure device (`D3DCREATE_PUREDEVICE`), which cannot return most of its states. |
| `SOFTWARE_VERTEXPROCESSING` | bool | 0 | Not 0: vertices are calculated by the processor, not by the graphics card. This key has priority over the two keys below. |
| `MIXED_VERTEXPROCESSING` | bool | 0 | Not 0: vertices can be calculated by the processor and by the graphics card. It counts only if `SOFTWARE_VERTEXPROCESSING` is 0. |
| `HARDWARE_VERTEXPROCESSING` | bool | 0 | Not read. **Graphics card calculates vertices if `SOFTWARE_VERTEXPROCESSING` and `MIXED_VERTEXPROCESSING` are 0.** |
| `LOCKABLE_BACKBUFFER` | bool | 0 | Not 0: game can read the back buffer directly, and multisampling is off. `0`: `LockBuffer` fails. Comment in the original `DACOM.INI` has the misspelt name `LOCAKABLE_BACKBUFFER`, which is not read. |
| `USE_SYSLOCK` | bool | 0 | `0`: textures and buffers are locked with `D3DLOCK_NOSYSLOCK`, so that a lock does not block the rest of Windows. |
| `HANDLE_SWAPLOSS` | bool | **1** | Not 0: renderer creates its buffers again after Direct3D has lost the device. |

### 8.2 Pipeline properties (read for every entry, default applies when absent)

| Key | ID | Default | Meaning |
|---|---|---|---|
| `TEXTURE` | 0 | 0x1 | `0`: models are drawn without textures. |
| `LIGHTING` | 1 | 0x1 | No code uses this property. The same line also sets the render state `LIGHTING`. |
| `TEXTURE_LOD` | 2 | 0x1 | `0`: only the largest mip level of a texture is loaded. |
| `TEXTURE_ALLOW_8BIT` | 3 | 0x0 | `0`: textures with 8 bits and a palette are not used. |
| `TEXTURE_ALLOW_32BIT` | 4 | 0x1 | `0`: textures with 32 bits per pixel are not used. |
| `TEXTURE_ALLOW_DXT` | 5 | 0x1 | `0`: DXT textures are not used. |
| `BROKEN_MULTITEXTURE` | 6 | 0x1 | No effect, because the number of texture stages of the graphics card replaces this value. |
| `VIEWSPACE_LIGHTS` | 7 | 0x1 | Not 0: lights are passed to Direct3D relative to the camera. `0`: in world coordinates. |
| `CLEAR_COLOR` | 8 | 0x0 | Colour that clears the screen at start. Client replaces it with its own colour. |
| `CLEAR_ZDEPTH` | 9 | 0x3F800000 (1.0f bits) | Depth that clears the depth buffer, as the bits of a float in hexadecimal. `0x3F800000` is 1.0. |
| `CLEAR_STENCIL` | 10 | 0xFFFFFFFF | Value that clears the stencil buffer. |
| `STATE_CACHE` | 11 | 0x1 | No code uses this value. |
| `BROKEN_MOD2X` | 12 | 0x0 | Not 0: blend operation `MODULATE2X` counts as not supported by the graphics card. |
| `BROKEN_FLIP` | 13 | 0x0 | Not 0: finished picture is always copied to the screen, never flipped. |

Each value is stored in the pipeline-state slot of that id. When `TEXTURE_ALLOW_8BIT`, `TEXTURE_ALLOW_32BIT` or `TEXTURE_ALLOW_DXT` is 0, the texture-format check rejects 8-bit palettised, 32-bit-per-pixel or DXT formats respectively.

### 8.3 Device ability overrides (honoured only when the key is present)

These keys override the capabilities derived from the Direct3D device caps (and from the MGSDB database). Each is read **only if the key exists** in the section; absent keys leave the detected value untouched. The value is an INI integer. Table and ability index: [RP9.cpp](../../src/Engine/RP9/RP9.cpp).

| Key | ID | Meaning |
|---|---|---|
| `DEVICE_GEOMETRY` | 4 | `1`: graphics card counts as able to transform and light vertices. Default graphics settings and default resolution use this value. |
| `TEXTURE_SQUARE_ONLY` | 5 | Not 0: all textures are made square. |
| `TEXTURE_MAX_WIDTH` | 6 | Maximum texture width in pixels for large pictures. Wider pictures are split. |
| `TEXTURE_MAX_HEIGHT` | 7 | Maximum texture height in pixels for large pictures. Higher pictures are split. |
| `TEXTURE_CUBEMAPS` | 8 | `0`: environment maps are off, and their option cannot be used. |
| `DEPTH_BIAS` | 9 | `0`: flat shadows are not drawn. |
| `FOG_VERTEX` | 10 | No code uses this value. |
| `FOG_PIXEL` | 11 | No code uses this value. |
| `FOG_RANGE` | 12 | No code uses this value. |
| `FOG_W` | 13 | Not 0: graphics card counts as able to draw fog by W depth. Cutscenes and nebulae use this value. |
| `RASTER_ANTIALIASEDGES` | 14 | No code uses this value. |
| `DEVICE_SUPPORT_LEVEL` | 15 | `1` (unknown hardware), `2` (driver not supported) or `3` (hardware not supported): game shows a warning at start. With any other value there is no warning. |
| `TEXTURE_TRILINEAR` | 16 | No code uses this value. |
| `DEVICE_BAD_MODE` | 17 | Screen modes of this width or wider are not used. `0`: no limit. |
| `DEVICE_BAD_4444` | 18 | No code uses this value. |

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
| `CLASS = fmt, fmt, ...` | text line, repeatable | built-in lists | Pixel formats that the game tries for one texture class, in this order. `CLASS` is the four-character name of the class. Shorter name gives a wrong class. Each format is `bits:red:green:blue:alpha` (five integers), separated by commas. Unknown formats are left out. Line for an existing class **replaces** its list. `;` starts a comment. |
| `clear` | bare line | n/a | Removes all texture classes, including the built-in ones. Every line that starts with `cle` counts as `clear`. |

---

## 9. `[SoundManager]` and `[AudioProperties]`

Read in `CSoundManager::StartupDevice` ([SoundManager.cpp](../../src/Engine/SoundManager/SoundManager.cpp)). `DALib::Startup` passes `SOUND_FLAG_HW2D | SOUND_FLAG_HW3D | SOUND_FLAG_RIGHT_HANDED | SOUND_FLAG_ALG_LIGHT` (0x113) to `StartupDevice`, so the defaults below enable 2D and 3D hardware, select the `LIGHT` software algorithm and use right-handed coordinates. `useEAX`, `createAll2DInSoftware` and `useNoHW` start disabled. Integer keys use the INI integer parser (1.1).

### 9.1 `[SoundManager]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `deviceID` | GUID text | `{00000000-0000-0000-0000-000000000000}` | Sound device: DirectSound GUID in braces (at most 39 characters). GUID of zeros selects the default device. A text that ends too early logs a warning and selects the default device. Digits are not checked. |
| `3D_SW_Algorithm` | enum | `LIGHT` | Requested algorithm for 3D sound in software: `FULL`, `LIGHT`, `BASIC`, `USER` or `NONE` (case-insensitive). The first four only change a line in FLSpew.txt, because DirectSound chooses the algorithm. With `NONE`, a sound that has neither a position nor a pan gets a buffer with pan control instead of a 3D buffer. |
| `useNoHW` | bool | 0 | `1`: hardware sound buffers are off by default. `use2DHW` and `use3DHW` then have the default 0. If one of them is set to 1 in the file, it still counts. |
| `rightHandedCoordinates` | bool | 1 | `1`: sound positions use a right-handed coordinate system. `0`: left-handed. |
| `createAll2DInSoftware` | bool | 0 | `1`: every 2D sound uses a software buffer. |
| `speakerConfiguration` | int | not applied | Speaker layout that the game sets in DirectSound: `1` = headphones, `2` = stereo, `7` = quad, `8` = surround (from the comment in the original file). Without this key or its value the game sets no layout. Value is not checked. |
| `maxSoundChannels` | int | 0 (automatic) | Maximum number of simultaneous sounds. `0`: number of free hardware buffers of the sound card, but at least 8. If the card reports none, the value stays 0. File of the decomp has 128. Original: 24. |
| `use2DHW` | bool | 1 | `1`: sounds without a 3D position can use hardware buffers. |
| `use3DHW` | bool | 1 | `1`: sounds with a 3D position can use hardware buffers. |
| `ALLOW_HW_TO_SW` | bool | 0 | `1`: playing sound can move from a hardware to a software buffer. It works only if `use2DHW` or `use3DHW` is on. |
| `ALLOW_SW_TO_HW` | bool | 0 | `1`: playing sound can move from a software to a hardware buffer. It works only if `use2DHW` or `use3DHW` is on. |
| `FORCE_FREQ_CONTROL_TO_SW` | bool | 1 | Sounds with variable pitch always use software buffers. `0`: they can use hardware buffers. |
| `NEVER_SET_START_POS` | bool | 0 | `1`: sound that starts late plays from its beginning. `0`: it starts at the position it would have reached by then. |
| `DISPLAY_EXTRA_DEBUG_INFO` | bool | 0 | `1`: extra messages about sounds are logged. |
| `max3DPan` | int | 100 (0x64) | How far a sound without a 3D buffer is panned to its direction, in percent. `100`: full pan when the sound is directly at the side. Value is not checked. |

### 9.2 `[AudioProperties]` (EAX reverb)

Float keys use a separate parser: the longest prefix of `0123456789eE.+-` is taken and converted with `atof`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `useEAX` | bool | 0 | `1`: EAX reverb is on. |
| `reverbBaseEnvironment` | int | 0 | EAX base environment preset. |
| `reverbMasterVolume` | float | 0.0 | Reverb master volume. |
| `reverbDecayTime` | float | 0.1 | Reverb decay time. |
| `reverbDamping` | float | 1.0 | Reverb damping. |
| `reverbMix` | float, stored as int | 0 | **Not read.** The original reads this key and does not use its value. |

None of the numeric ranges are validated.

---

## 10. `[Alchemy]` (particle effects)

Read by `CreateParticlePools` ([AppearancePool.cpp](../../src/Engine/Alchemy/AppearancePool.cpp)) with the INI integer parser. The section is read when the Alchemy component starts and sizes the appearance pools.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `FxBasicAppearance.poolSize` | int | 1000 | Maximum number of basic particles at the same time. `0`: none. Value is not checked. |
| `FxParticleAppearance.poolSize` | int | 1000 | Maximum number of particle effects at the same time. It counts effects, not their particles. |
| `FxRectAppearance.poolSize` | int | 1000 | Maximum number of rectangle particles at the same time. |
| `FxPerpAppearance.poolSize` | int | 1000 | Maximum number of perpendicular-quad particles at the same time. |
| `FxMeshAppearance.poolSize` | int | 1000 | Maximum number of mesh appearances at the same time. According to the original comment, 1000 is enough for all trade lane rings of a system. |
| `FxOrientedAppearance.poolSize` | int | 1000 | Maximum number of oriented particles at the same time. |
| `FLDustAppearance.poolSize` | int | 1000 | Maximum number of dust particles at the same time. |
| `FLBeamAppearance.poolSize` | int | 1000 | Maximum number of beam segments at the same time. |
| `Alchemy.useMaterialBatcher` | bool | 1 (not read) | **Not read.** The original reads this key and does not use its value. |

Comments in the original file mention `Alchemy.maxVertices` / `Alchemy.maxIndices`; the code does not read these keys.

---

## 11. `[Deformable]`

Read by `CDeformable::InitializeFromDescriptor` ([Deformable.cpp](../../src/Engine/Deformable2/Deformable.cpp)) with the INI integer parser.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DeformRate` | int | 0 | How often the skin of a character model is updated, in times per second. `0`: in every frame. Characters start at different times, so that they are not all updated in the same frame. Value is not checked. |

---

## 12. Shading: `[MaterialBatcher]`, `[BatchedMaterials]`, `[MaterialMap]`, `[TextureLibrary]`, `[TextureFormatMaps]`

### 12.1 `[MaterialBatcher]`

Read by `CMaterialBatcher::StartupFromOuter` ([MaterialBatcher.cpp](../../src/Engine/Shading/MaterialBatcher.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `BufferSize` | int | 0x100000 (1 MiB) | Size in bytes of the memory for batched draw calls. If it is too small, the game allocates more and logs one warning. Value is not checked. |
| `Bin1SortOrder` | int | 2 | Drawing order of transparent materials, sorted by depth: `2` = ascending, `3` = descending, `4` and `5` = the same two with the triangles of each draw sorted too. Any other value draws no transparent batched materials. `1`, `6` and `7` also log a warning. |

### 12.2 `[BatchedMaterials]`

Read by `CMaterialBatcher::ParseBatchedMaterials` ([MaterialBatcher.cpp](../../src/Engine/Shading/MaterialBatcher.cpp)); repeatable lines, evaluated in file order.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `Type` | regular expression | none | Materials that are drawn in batches, selected by type. Value is a regular expression for the type name (after remapping). Repeatable. |
| `Name` | regular expression | none | Materials that are drawn in batches, selected by name. Value is a regular expression. Write it in lower case, because material names are converted to lower case first. Repeatable. |

Any other key is ignored. A line must contain `=`. The expression language is the small Henry-Spencer-style engine in `Shading/MaterialRegex.cpp` (see the shipped example `Type = .*OcOt`). The first rule that matches wins.

### 12.3 `[MaterialMap]`

Read by `CMaterialLibrary::InitializeBase` ([MaterialLibrary.cpp](../../src/Engine/Shading/MaterialLibrary.cpp)). Each line is one rewrite rule; rules are inserted at the front of the list, so **later lines are evaluated first** ("put more specific last").

| Line form | Meaning |
|---|---|
| `TypePattern = NewType` | One `=`: a *type* rule. When the material's type string matches `TypePattern`, its type becomes `NewType`. |
| `name = NamePattern = NewType` | Two `=`: the word before the first `=` selects the kind. The selector `name` (case-insensitive) makes it a *name* rule (the pattern is matched against the material name); any other selector makes it a type rule. The pattern is the text between the first and last `=` (so a pattern cannot contain `=`). |

`NewType` is cut to 63 characters. Each rule logs an "Adding material map" notice. Example (synthetic): `name = ^glass_.* = SomeGlassMaterial`.

### 12.4 `[TextureLibrary]`

Read in the `CTextureLibrary` startup ([TextureLibrary.cpp](../../src/Engine/Shading/TextureLibrary.cpp)) with the INI integer parser. A comment in the original `DACOM.INI` states that the client's `PerfOptions.ini` overrides these settings (see [client-ui-config.md](client-ui-config.md)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `TEXTURE_LOD_LOAD` | int | 1 | Not 0: all mip levels of a texture are loaded, up to the size in `TEXTURE_LOD_LOAD_MIN`. `0`: only the largest level is loaded. |
| `TEXTURE_LOD_LOAD_MIN` | int | 0 | Largest width and height in pixels of a loaded texture, for example 128. Larger mip levels are skipped. `0`: no limit. |

### 12.5 `[TextureFormatMaps]` (optional)

Read by `FormatMapLoadFromParser`; not present in the file in `bin\`. The library first installs eight built-in rows, then appends one row per line. A line with a key beginning `cle` (three characters compared) empties the table, built-in rows included.

| Line | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `f0:f1:f2:f3:f4:f5 = FOUR` | text line, repeatable | built-in rows | Selects the texture class in which textures of a format are stored. Left of `=`: six fields separated by blanks or `:`. They are bits per pixel, then red, green and blue bits, then alpha bits twice. Each field is a number or `*` for any number. Right of `=`: four characters of the texture class (for example `DAOP`, `DAA1`, `DAA4`, `DAA8`, `DAOT`). Unknown class gives no format. The first line that matches counts. DXT textures keep their format. A line without a class is ignored. `;` starts a comment. |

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

## 14. Dev `bin\DACOM.INI` against the code

[The development configuration](../../bin/dacom.ini) uses the defaults in this reference for omitted keys.

* `[RenderPipeline]` sets `HANDLE_SWAPLOSS = false`, overriding the default of 1. `USE_SYSLOCK = false` and `HARDWARE_VERTEXPROCESSING = true` have the same effect as the defaults.
* `[Alchemy]` changes seven of the eight default pool sizes. `FxBasicAppearance.poolSize` stays at 1000 and `FxOrientedAppearance.poolSize = 0` disables its pool.
* Uncommenting `DEVICE_GAMMA`, `LOCAKABLE_BACKBUFFER` (spelled this way in the original file), `Alchemy.maxVertices` or `Alchemy.maxIndices` has no effect.
* If no loaded library registers a component listed under `[System]`, the manager logs `FAILED` and skips that component.

The client reads `PerfOptions.ini`, `freelancer.ini` and the game data separately. Keep `JFLP.dll` and `HudShift.dll` out of `[Libraries]` in `bin/DACOM.INI` because both patch fixed addresses in the original binaries.

## See also

* [parsers.md](parsers.md): the two parsers (`IProfileParser` here, `INIReader` for game data).
* [freelancer-ini.md](freelancer-ini.md): `freelancer.ini`, whose `[Freelancer]` data path is the root of all game data.
* [client-audio-misc.md](client-audio-misc.md), [client-world-fx.md](client-world-fx.md), [server.md](server.md).
