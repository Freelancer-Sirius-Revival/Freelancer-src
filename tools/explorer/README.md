# Freelancer Code Explorer

The Code Explorer shows the source code with links between C++ symbols, class hierarchies, INI keys,
addresses of Freelancer 1.1, the architecture guides and frame captures that show individual draw
calls. This page describes how to run it, its functions, the formats of its pages and how it is
built and published.

The Explorer is online at <https://chaosgrid.github.io/Freelancer-Decomp>. It shows the latest
release; the selector in the header switches to the `master` branch
([versions](#versions)).

## Quick start (offline, no Node.js or pip packages required)

Double-click `tools/explorer/open.bat`. On first launch the script indexes the source code,
starts a local HTTP server on `127.0.0.1` and opens your browser.

The repository includes the compiled interface in `tools/explorer/ui/`. The generator needs
Python, the headers of Visual Studio (with MFC) and the Windows SDK, and `libclang.dll`, which the
Visual Studio component *C++ Clang Compiler for Windows* and LLVM install. `LIBCLANG_PATH` can name
another copy. The first extraction parses more than 800 source files, which takes several minutes, and
writes about 500 MB below `tools/explorer/`. Later runs parse only files that have changed or include
a changed header.

Open **Docs** to search by title or path, follow section links or jump to a source line.
**Guides** contains the architecture articles. **Systems** groups the code by feature.
**Reference** lists all types, INI files, settings and addresses of the original.
Edit the original Markdown under `docs/`. The launcher refreshes the local copy in
`data/documents/`, including linked project files and images.

To run the same steps manually, open a terminal in the repository root.

```powershell
# 1. Extract the code model and validate guides (cached per TU under tools/explorer/.cache/tu/)
python -m tools.explorer.generator extract

# 2. Start the local server and open in your browser
python -m tools.explorer.generator serve
```

`extract` uses MSVC-compatible arguments (`BASE_CLANG_ARGS` and `MSVC_TOLERANCE_ARGS` in
`clang_extract.py`). For each translation unit that fails to parse, the command prints
the reason from `KNOWN_PARSE_ERRORS` or marks it `NEW` and prints the first diagnostic.

**Extraction options**

- `--jobs N`: set parallel libclang worker count (defaults to `cpu_count - 2`).
- `--only Common,Server`: extract only a subset of modules for fast iteration.
- `--out DIR`: write JSON shards to a custom directory (default: `tools/explorer/web/public/data`).
- `--cache DIR`: override per-TU cache directory.

**Server options**
- `--port 8080`: bind a specific localhost port (default `0` picks a free port).
- `--no-browser`: start the server without launching a browser tab.
- `--extract-if-missing`: run `extract` first when `overview.json` is missing or files under `docs/architecture` or `docs/atlas` have changed, and refresh `data/documents/` and `data/ini/` when repository reference docs have changed.

## Search, source navigation and visual examples

- **Back to top** appears beside the page title when you scroll past the main heading. In source files, the path and line controls stay visible above the code.
- **Guides** filters by topic and searches tags, titles, summaries, section headings and linked symbols. Click a tag on a guide to find related guides. Choose **Visual examples** in a guide to jump to a diagram, image, clip or frame.
- **Trace draws** opens the finished frame. Pick a point, then choose a draw to inspect its call stack and render state. The probe groups pixels into mask cells. A match means at least one pixel in the cell changed during that draw, even if a later draw covered it.
- **Compare** splits the selected draw or stage and the finished frame. Drag the divider or use the arrow keys.
- **Diagrams and class hierarchies** zoom around the pointer with the mouse wheel. Drag with the middle mouse button to pan. **Fit** shows the whole diagram and **Actual size** returns to 100%. Once the diagram fits, scrolling down resumes page scrolling.
- **Pictures** open enlarged. Press `Z` for actual size, drag to pan, use the arrow keys to browse and press `Esc` to close.
- **Search** opens with `/`. It searches code, INI keys, original addresses and the text of docs and guides. Every word must match. Text in quotes, such as `"IClient::Login"`, finds only names, paths and documentation with exactly this text. Select a documentation match to jump to its section. Choose **Show all results** and then **Docs and guides** to see every matching section.
- **Types** under **Reference** lists every class, struct and enum from A to Z. It can be filtered by name or description, kind and module; the description is the first sentence of the comment in the source.
- **Referencing files** on a symbol page can be filtered by path or module. **Preview** shows the source around each reference.
- **Source files** accept a line number or range such as `40-55` in the sticky header. You can also click a line number and Shift-click another. The URL includes the selection and preserves the link back to the guide or trail.
- **Definition previews** open when you hover over or focus a linked symbol. Press `F2` to scroll inside a preview and `Esc` to dismiss it. Jump to the declaration, definition, type or a referencing file. Clicking the original link still opens its symbol page.
- **Library calls** with dotted underlines show the compiler signature, header and a short description. The offline descriptions cover selected Windows and C runtime calls.
- **Source folders** open from the path above the code. Select `Engine` to see its immediate subfolders and files across modules.

## Guide validation

Validate all Markdown guides under `docs/architecture/` (front matter, inline `[[...]]` links, `:::excerpt` blocks, `:::media` blocks, `:::frame` dissection bundles, inline images, and Mermaid `%% anchor` nodes) without rebuilding the web UI:

```powershell
python -m tools.explorer.generator validate-guides
```

If extracted symbol shards exist under `tools/explorer/web/public/data/`, the command uses them. Otherwise it runs the cached libclang extraction first. Pass `--reparse` to force re-checking against current sources.

## Systems page formats

Systems groups the code by game feature. Its content is Markdown with front matter under `docs/atlas/`, written by hand and checked against the code model:

- `subjects/<slug>.md`: one subject (front matter `title`, `summary`, `icon`, `order`, optional `guides`). Two or three sentences, then `## Entry points` with 5 to 10 lines `- [[Symbol or file]]: why`, `## Modules` with lines `- Module: text`, and `## Data files` with lines `- PATH [Section] [Section]: text`; each `[Section]` must be an INI section the code reads (the INI index).
- `trails/<slug>.md`: a walk along a runtime path (front matter `title`, `summary`, `icon`, `subjects`). Each `## Step` heading is one step with one or two sentences and exactly one `:::excerpt` block (a symbol or file with `from` / `to` patterns, as in the guides, at most 40 lines). Step headings are plain text. Bugs of the original game use the [quote of the guides](../../docs/architecture/README.md#bugs-of-the-original-game).
- `trees/<slug>.md`: a class family tree (front matter `title`, `summary`, `icon`, `root`, `subjects`, optional `max_depth` and `exclude`). The tree is built from the extracted inheritance below `root`; `## Classes` holds one line per class, `- [[Class]] (icon): what it adds over its parent`. A note for a class outside the tree is an error; a class without a note is a warning.
- `modules/<Module>.md`: the entry points of a module page (front matter `module`, `subjects`). A paragraph on what the module is for, then `## Entry points` with `- [[Symbol or file]]: note` lines.

Systems pages use the same `[[...]]` links as guides. Store 24 by 24 pixel SVG icons in
`web/src/icons/`. Use `currentColor` for strokes and class `a` for the accent group.

During extraction the generator checks icon names, symbols, files, line ranges, guide and
subject IDs, modules and INI sections. An invalid reference stops extraction and reports
the file and line. To check the existing index, run either command below.

```powershell
python -m tools.explorer.generator validate-atlas            # check only
python -m tools.explorer.generator validate-atlas --write    # check and rewrite data/atlas/
```

## INI browser

The page **INI files** (`#/ini`) under **Reference** shows the sections and keys of every data file. Its texts come from the key tables in `docs/ini/` and `docs/developer_switches.md`, its source lines from the INI index of the code. Two files in `tools/explorer/data/` belong to it:

- `ini_files.json`: the data files with their topic, and the headings of the reference whose tables describe them. Every key table of the reference must belong to a file. `links` names the section of another file that a value refers to.
- `ini_differences.json`: keys that only the code or only the reference has, each with a reason.

`extract` prints keys that the code reads and the reference does not describe, keys that the reference describes and no code reads, and entries of `ini_differences.json` that are no longer needed. An unknown heading, section or key in `ini_files.json` stops it. To check a change of the reference without a new extraction:

```powershell
python -m tools.explorer.generator validate-ini            # check only
python -m tools.explorer.generator validate-ini --write    # check and rewrite data/ini/
```

A key counts as described when a table has a row for its section, or when a shared table names the function that reads it. Rows whose text says that the key has no effect, or that only the decomp has it, get a mark on the page.

## Running unit tests

```powershell
python -m unittest discover -s tools/explorer/generator/tests -v
```

## Web interface development

Use Node.js 20 or later to edit the Svelte or TypeScript source in `tools/explorer/web/src/`. Run these commands from the repository root.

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
    ini_files.json             Data files of the INI browser and their tables in docs/ini
    ini_differences.json       Accepted differences between the INI reference and the code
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
    ini_reference.py           Parser of the key tables in docs/ini
    ini_browser.py             Joins the tables with the extracted keys (`data/ini/`)
    versions.py                Version list of the published site (`data/versions.json`)
    cli.py                     CLI entry point (`extract`, `validate-guides`, `validate-atlas`, `validate-ini`, `serve`, `versions`)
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

The workflow `.github/workflows/explorer.yml` runs full extraction in CI with per-TU caching:

1. Runs on `windows-latest`, which includes MSVC STL, ATL/MFC, and Windows SDK headers.
2. Locates `libclang.dll` from Visual Studio (or installs the PyPI `libclang` wheel if absent) and passes MSVC/SDK include paths explicitly via `-isystem`, so extraction does not require the v145 MSBuild toolset.
3. Restores and saves the per-TU gzipped content-hash cache (`tools/explorer/.cache/tu`) with `actions/cache`.
4. Validates all guides under `docs/architecture/` (and copies referenced media assets), builds the UI shell, combines it with the extracted `data/` shards, and deploys to GitHub Pages with `actions/deploy-pages`.

### Versions

The site has the latest release at its root and `master` in `master/`. Each version has its own data, extracted by the code of its tag or branch. Both have the interface of `master`, which must be able to read the data of the latest release. The selector in the header opens the same page in the other version.

- The workflow takes the latest release of GitHub (no drafts and no pre-releases). A release without `generator/versions.py` in its tag is not offered; `master` is then at the root and there is no selector.
- The data of a release is extracted once and kept with `actions/cache`.
- `.github/workflows/explorer-release.yml` starts the workflow of `master` when a release is published.
- `python -m tools.explorer.generator versions <site> --release <tag>` writes `data/versions.json` of both versions. A local Explorer has no selector.

### One-time repository setup

1. In GitHub repository **Settings -> Pages**, set **Build and deployment -> Source** to **GitHub Actions**.
2. Push to the default branch (`master`) or trigger the **Build and Deploy Code Explorer** workflow manually from the **Actions** tab.
