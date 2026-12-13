# Freelancer Code Explorer

Interactive static web explorer for the Freelancer C++ codebase: process/module dependency graph, subsystem trees, syntax-highlighted source with clickable symbol links, class hierarchies, cross-module symbol references, mechanically extracted INI data keys, retail address lookup, and build-validated architecture guides with interactive draw-by-draw frame dissections.

## Quick start (offline, no Node.js or pip packages required)

The compiled web UI shell is committed under `tools/explorer/ui/`, and the Python generator uses only the Python standard library plus Visual Studio's bundled `libclang.dll`.

Double-click `tools/explorer/open.bat`. If the code model has not been extracted yet, it runs extraction automatically, then starts a local HTTP server on `127.0.0.1` and opens your browser.

**Docs** opens the repository documentation inside the Explorer. Search by title or file path, follow section links, or open a source reference at its line. Architecture articles open in **Guides** and the subject pages live in **Systems**. The generator copies Markdown from `docs/`, `docs/re/`, `docs/ini/`, the guide format page, referenced project files and images to `data/documents/`. Edit the originals in the repository. The launcher refreshes the copy when files change.

**Or from a terminal at the repository root (`fl-decomp/`):**

```powershell
# 1. Extract the code model and validate guides (cached per TU under tools/explorer/.cache/tu/)
python -m tools.explorer.generator extract

# 2. Start the local server and open in your browser
python -m tools.explorer.generator serve
```

`extract` parses with MSVC-compatible arguments (`BASE_CLANG_ARGS` and `MSVC_TOLERANCE_ARGS` in `clang_extract.py`) and lists every translation unit that libclang does not parse cleanly; one named in `KNOWN_PARSE_ERRORS` is printed with its reason, any other as `NEW` with its first diagnostic.

Optional `extract` flags:
- `--jobs N`: set parallel libclang worker count (defaults to `cpu_count - 2`).
- `--only Common,Server`: extract only a subset of modules for fast iteration.
- `--out DIR`: write JSON shards to a custom directory (default: `tools/explorer/web/public/data`).
- `--cache DIR`: override per-TU cache directory.

Optional `serve` flags:
- `--port 8080`: bind a specific localhost port (default `0` picks a free port).
- `--no-browser`: start the server without launching a browser tab.
- `--extract-if-missing`: run `extract` first when `overview.json` is missing or files under `docs/architecture` or `docs/atlas` have changed, and refresh `data/documents/` when repository reference docs have changed.

## Reading in the explorer

- **Guides** searches titles, summaries, section headings and linked symbols. Choose **Visual examples** in a guide to jump to a diagram, image, clip or frame.
- **Trace draws** opens the finished frame. Pick a point, then choose a draw to inspect its call stack and render state. The probe groups pixels into mask cells. A match means at least one pixel in the cell changed during that draw, even if a later draw covered it.
- **Compare** splits the selected draw or stage and the finished frame. Drag the divider or use the arrow keys.
- **Diagrams** have zoom, fit and actual size controls. Drag with the middle mouse button to pan.
- **Pictures** open enlarged. Press `Z` for actual size, drag to pan, use the arrow keys to browse and press `Esc` to close.
- **Search** opens with `/`. Results prioritize exact full names, then short names and prefixes.
- **Referencing files** on a symbol page can be filtered by path or module. **Preview** shows the source around each reference.
- **Source files** accept a line number or range such as `40-55` in the sticky header. You can also click a line number and Shift-click another. The URL includes the selection and preserves the link back to the guide or trail.
- **Definition previews** open when you hover over or focus a linked symbol. Press `F2` to scroll inside a preview and `Esc` to dismiss it. Jump to the declaration, definition, type or a referencing file. Clicking the original link still opens its symbol page.
- **Library calls** with dotted underlines show the compiler signature, header and a short description. The offline descriptions cover selected Windows and C runtime calls. For example, open `src/Engine/DACOM/DACOM.cpp` and compare `PostQuitMessage` and `abort` inside `DefaultDump`.
- **Source folders** open from the path above the code. Select `Engine` to see its immediate subfolders and files across modules.

## Validating architecture guides (fast check)

Validate all Markdown guides under `docs/architecture/` (front matter, inline `[[...]]` links, `:::excerpt` blocks, `:::media` blocks, `:::frame` dissection bundles, inline images, and Mermaid `%% anchor` nodes) without rebuilding the web UI:

```powershell
python -m tools.explorer.generator validate-guides
```

(`validate-stories` remains accepted as a compatibility alias.) If extracted symbol shards already exist under `tools/explorer/web/public/data/`, validation runs in under two seconds. Otherwise it runs the cached libclang extraction first. Pass `--reparse` to force re-checking against current sources.

## Systems: subjects, trails, family trees and module texts

Systems groups the code by game feature. Its content is Markdown with front matter under `docs/atlas/`, written by hand and checked against the code model:

- `subjects/<slug>.md`: one subject (front matter `title`, `summary`, `icon`, `order`, optional `guides`). Two or three sentences, then `## Entry points` with 5 to 10 lines `- [[Symbol or file]]: why`, `## Modules` with lines `- Module: text`, and `## Data files` with lines `- PATH [Section] [Section]: text`; each `[Section]` must be an INI section the code reads (the INI index).
- `trails/<slug>.md`: a walk along a run-time path (front matter `title`, `summary`, `icon`, `subjects`). Each `## Step` heading is one step with one or two sentences and exactly one `:::excerpt` block (a symbol or file with `from` / `to` patterns, as in the guides, at most 40 lines). Step headings are plain text.
- `trees/<slug>.md`: a class family tree (front matter `title`, `summary`, `icon`, `root`, `subjects`, optional `max_depth` and `exclude`). The tree is built from the extracted inheritance below `root`; `## Classes` holds one line per class, `- [[Class]] (icon): what it adds over its parent`. A note for a class outside the tree is an error; a class without a note is a warning.
- `modules/<Module>.md`: the entry points of a module page (front matter `module`, `subjects`). A paragraph on what the module is for, then `## Entry points` with `- [[Symbol or file]]: note` lines.

Inline `[[...]]` references work as in the guides. Icons are the SVG files in `web/src/icons/` (24x24, strokes in `currentColor`, the accent detail in a group of class `a`); a name that is not a file there is an error. Every symbol, file, line range, guide slug, subject slug, module and INI section the content names is resolved; an error names the content file and line. `extract` runs the check and fails on an error; the fast check against the extracted data is:

```powershell
python -m tools.explorer.generator validate-atlas            # check only
python -m tools.explorer.generator validate-atlas --write    # check and rewrite data/atlas/
```

## Running unit tests

```powershell
python -m unittest discover -s tools/explorer/generator/tests -v
```

## Developing the web UI (Node.js 20+ required only when editing `tools/explorer/web/src/`)

Only needed if you modify the Svelte/TypeScript frontend:

```powershell
npm --prefix tools/explorer/web install
npm --prefix tools/explorer/web run dev    # live-reload dev server
npm --prefix tools/explorer/web run check  # TypeScript + Svelte type check
npm --prefix tools/explorer/web run build  # rebuilds committed tools/explorer/ui/
```

## Layout

```text
tools/explorer/
  open.bat                     Double-click Windows launcher (extract if needed + local server)
  ui/                          Committed prebuilt static UI shell (index.html + assets/)
  data/                        Committed metadata tables
    module_descriptions.json   Short module summaries and overview grouping
    processes.json             Client / dedicated server / list server module lists
    retail_bases.json          Original PE ImageBase and load ranges per module
  generator/                   Python extractor, local server, guide validator, and unit tests
    projects.py                Solution (.sln) and .vcxproj parser
    clang_extract.py           ctypes libclang AST extractor with content-hash TU cache
    external_calls.py          Offline signatures and short descriptions for SDK/CRT calls
    retail_extract.py          // Retail: 0x... extractor and address/offset resolver
    ini_extract.py             Mechanical INIReader / IProfileParser key extractor
    model_builder.py           Sharded versioned JSON model assembler
    documents.py               Repository documentation bundler (`data/documents/`)
    guides.py                  Markdown guide parser, excerpt/media/frame resolver, anchor validator
    media_size.py              Pixel size of guide pictures and clips from their file headers
    atlas.py                   Systems content parser and validator (docs/atlas/) and its data/atlas/ output
    cli.py                     CLI entry point (`extract`, `validate-guides`, `validate-atlas`, `serve`)
    tests/                     Unit tests
  web/                         Vite + TypeScript + Svelte 5 frontend source
    src/icons/                 The explorer's own line icons (SVG, drawn for the explorer)
```

## Added packages

- **Python**: none locally (pure standard library + `ctypes` against Visual Studio's `libclang.dll`). In GitHub Actions CI, `libclang` is installed from PyPI if Visual Studio's `libclang.dll` is not present on the runner.
- **npm (`tools/explorer/web/package.json`)**:
  - Runtime: `cytoscape`, `cytoscape-elk`, `elkjs`, `shiki`, `minisearch`, `mermaid`, `marked`, `@fontsource/barlow-semi-condensed`, `@fontsource/barlow`, `@fontsource/jetbrains-mono`. The fonts are bundled into `ui/assets/` (latin subsets, woff2 and woff); the site makes no request outside its own folder. Barlow Semi Condensed sets headings and navigation, Barlow the interface and guide text, JetBrains Mono the code. All three are under the SIL Open Font License 1.1; the build copies each package's licence text to `ui/assets/licenses/`.
  - Dev/build: `svelte`, `@sveltejs/vite-plugin-svelte`, `svelte-check`, `vite`, `typescript`, `tslib`, `@types/cytoscape`.

## Publishing to GitHub Pages

The workflow `.github/workflows/explorer.yml` implements **option (a): full extraction in CI with caching**:

1. Runs on `windows-latest`, which includes MSVC STL, ATL/MFC, and Windows 10/11 SDK headers.
2. Locates `libclang.dll` from Visual Studio (or installs the PyPI `libclang` wheel if absent) and passes MSVC/SDK include paths explicitly via `-isystem`, so extraction does not require the v145 MSBuild toolset.
3. Restores and saves the per-TU gzipped content-hash cache (`tools/explorer/.cache/tu`) with `actions/cache`.
4. Validates all guides under `docs/architecture/` (and copies referenced media assets), builds the UI shell, combines it with the extracted `data/` shards, and deploys to GitHub Pages with `actions/deploy-pages`.

### One-time repository setup

1. In GitHub repository **Settings -> Pages**, set **Build and deployment -> Source** to **GitHub Actions**.
2. Push to the default branch (`master`) or trigger the **Build and Deploy Code Explorer** workflow manually from the **Actions** tab.
