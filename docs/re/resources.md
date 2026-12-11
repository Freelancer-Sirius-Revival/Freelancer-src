# PE resources (string / HTML / VERSIONINFO)

The client texts (IDS, infocard HTML, versions) are stored in resource DLLs that contain no code. The decomp builds them from resource scripts. This page describes the scripts, their encoding and the resource projects of the solution. The scripts and the shared property sheet `ResourceDll.props` are in `src/Game/Resources/`.

The client IDS are in separate resource DLLs. `WinMain` calls `LoadLibrary("resources.dll")`, then `[Resources]` in `freelancer.ini` lists the others (`LoadClientINIData`, `DataConfigProgress.cpp`). The lookup uses `FindResourceExA(RT_STRING / RT_HTML)`.

## The scripts

Each resource DLL has a script `src/Game/Resources/<module>/<module>.rc` with sidecar HTML, ICO and BMP files beside it. The scripts hold the resources of the original DLLs and are maintained as source.

## Encoding

The scripts are UTF-8. `ResourceDll.props` sets `rc.exe /c65001` for all resource DLLs and all configurations.

The scripts hold characters outside ASCII directly in UTF-8 (for example the `ü` of Saarbrücken, U+00FC). They do not use single-byte octal escapes, because `rc.exe` decodes those through the code page, and under UTF-8 this gives U+FFFD.

In the built PE, `RT_STRING` stores length-prefixed UTF-16. The client reads these words directly, and there is no UTF-8 conversion on this path. `RT_HTML` comes from UTF-16LE sidecar files with a BOM. The compiler includes them as binary data and does not change the encoding.


## Solution

The solution is flat. Folders in Visual Studio are created by hand. Do not name a folder `Resources`, because Visual Studio confuses it with the `resources` project.

- **Resource DLLs** (`src/Game/Resources/`, `/NOENTRY`) build into `bin\`: `resources`, `InfoCards`, `MiscText`, `NameResources`, `EquipResources`, `OfferBribeResources`, `MiscTextInfo2`, `serverresources`.
- **Code:** the DLLs, `Common.lib` and the exe. Most code modules have their own `.rc` with a VERSIONINFO. Common also has a debug MENU and DIALOGEX, and its VERSIONINFO is removed so that it does not duplicate the one of the exe.
- **freelancer** is the client exe. `src/Freelancer/Resources/freelancer.rc` holds ICON 103 and VERSIONINFO.

`Content.dll` has no VERSIONINFO.

`serverresources`: `rc.exe` does not accept the binary `RT_TOOLBAR` (type 241 plus `.bin`) as a TOOLBAR script. The resource is skipped, and the rest is in the DLL.


## What the resource DLLs provide

Resource DLLs provide STRINGTABLE, HTML and VERSIONINFO. They are loaded from the program folder.

The client and Common interpret RDL, build NeuroNet controls and display text. A text in a resource DLL does not show that these parts are correct.
