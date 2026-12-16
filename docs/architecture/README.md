# Architecture guides

The [Code Explorer](../../tools/explorer/README.md) combines these Markdown guides with generated modules, files, symbols, class hierarchies, cross-references, INI keys and original addresses.

Link code by symbol name or repository path. The build checks each reference against the current source and reports missing symbols, files and excerpt patterns.

## Guide format

Each guide is a Markdown file `docs/architecture/<slug>.md` with YAML front matter:

```yaml
---
title: Engine equipment and cruise state
summary: How CEEngine attaches to a ship, registers as a physics controller, and drives normal and cruise thrust.
tags: [Ships, Equipment, Physics]
audience:
  - contributors
  - modders
symbols:
  - CEEngine
  - CPhysControllerEquip
  - CInternalEquip
  - Archetype::CEngineArchetype
depends_on: []
pipeline_test: false
---
```

Every guide needs a title, summary, tags, audience and symbols.
- `title`: short article title.
- `summary`: one-sentence summary shown on the guide index page.
- `tags`: topics used to filter guides. Pick two or three from the guide index when possible. Reuse the spelling and capitalisation so related guides appear together.
- `audience`: list containing one or more of `contributors`, `modders`.
- `symbols`: list of primary symbol anchors this article explains. Each entry is validated against the extracted model and linked on the symbol page.
- `cover` (optional): relative image path under `docs/architecture/` (for example `media/<slug>/cover.svg`) displayed as the 16:9 card cover on the Guides index and banner at the top of the guide. For a new guide, copy [the ship guide cover](media/ship-anatomy/cover.svg). Keep the 640 × 360 grid, corner brackets, header and footer. Update the SVG IDs, category, module names and footer, then draw the central schematic. Put screenshots in the article.
- `depends_on` (optional): list of guide slugs a reader should read first.
- `pipeline_test` (optional, default `false`): marks a placeholder guide used only to exercise the build pipeline.

### Inline symbol and file links

Refer to a symbol or file in prose with double brackets:

- `[[CShip::SetTarget]]` renders as a link to the symbol page for `CShip::SetTarget`.
- `[[CShip::SetTarget|SetTarget]]` uses a shorter display label while still validating `CShip::SetTarget`.
- `[[Common::CShip]]` disambiguates a symbol name that exists in more than one module.
- `[[src/Game/Common/Equipment/EEngine.cpp]]` renders as a link to the file view.

### Code excerpts by symbol

Embed live source code from the repository with a `:::excerpt` block:

```markdown
:::excerpt CEEngine::CEEngine
from: BuildNozzleHPName
to: EnableController
caption: Exhaust nozzle enumeration and initial activation in CEEngine::CEEngine
:::
```

- The target after `:::excerpt` is a symbol anchor (function, method, constructor, class, struct, enum) or a repository-relative file path.
- Without `from:` and `to:`, the directive embeds the entire definition body of the symbol.
- With `from:` and `to:` (regular expressions matched within the symbol's body), the directive embeds the inclusive line range from the first match of `from:` to the first subsequent match of `to:`.
- The rendered block shows the resolved file path and line numbers and links directly to the file view.
- If the symbol is missing or either pattern fails to match, the build and validator exit with an error naming the guide file and directive.

### Diagrams with symbol-linked nodes

Use standard fenced `mermaid` code blocks (`flowchart`, `sequenceDiagram`, or `stateDiagram-v2`) and attach symbol anchors with `%% anchor` comments:

````markdown
```mermaid
flowchart LR
  Ctor["CEEngine::CEEngine"] --> Act["CEquip::Activate"]
  Act --> En["CEEngine::EnableController"]
  %% anchor Ctor -> CEEngine::CEEngine
  %% anchor Act -> CEquip::Activate
  %% anchor En -> CEEngine::EnableController
```
````

- Every `%% anchor <nodeId> -> <symbolOrFile>` line is validated against the extracted model.
- The comment lines are stripped before Mermaid renders the diagram; the explorer binds click handlers on each anchored node to open the corresponding symbol or file page.

### Mission trigger branches

A fenced `mission-branch` block embeds a distance slider and a watched trigger's state selector. See [Mission triggers, objectives and dialogue](mission-scripting.md) for a complete example. Use three decoded `[Trigger]` sections with the original key spelling.

1. Start with `Cnd_DistShip = inside, Player, <object>, <metres>`, one `Act_SetNNObj` and an `Act_ActTrig` for each watcher. Use a positive integer distance without a timer.
2. Provide two `Cnd_WatchTrigger` sections that test the same trigger for `ON` and `OFF`. Each must deactivate the other with `Act_DeactTrig`.
3. Add a `; outcome = ...` comment to each watcher describing its effect. The viewer highlights the matching branch for a single heartbeat. It does not execute the rest of the script.

### Images and video (`:::media` and inline images)

Store visual assets (diagrams, screenshots, animated GIFs, and short video clips) under `docs/architecture/media/<guide-slug>/...`. Supported image formats are `.png`, `.webp`, `.jpg`, `.jpeg`, `.svg`, and `.gif` (`mediaKind: "image"`). Supported video formats are `.webm` and `.mp4` (`mediaKind: "video"`).

Embed a captioned image or video clip with a `:::media` block:

```markdown
:::media media/mission-scripting/checkpoint.mp4
caption: King changes course when he enters the 50 m checkpoint.
alt: A cyan track bends north where it crosses the yellow sphere.
symbols: [CCndDistVec::Matches, CMissionScript::DispatchTriggerEvent]
recipe: tools/harnesses/fl_probe/scenarios/scene_mission_checkpoint.ini
:::
```

- Use a path relative to `docs/architecture/` after `:::media`. External URLs and paths outside this directory are invalid.
- `caption:` (optional) displays a caption below the viewer.
- `alt:` (optional) sets alternative text; when omitted, it falls back to `caption` or the file name.
- `symbols:` (optional) accepts an inline `[SymA, SymB]` list or a YAML `- SymA` list, resolving each anchor and linking the guide from those symbol pages.
- `recipe:` (optional) names a repository-relative capture or generation script path.
- Inline Markdown images (`![alt](media/<slug>/example.png)`) are also supported in prose outside code spans; the generator validates that the target file exists under `docs/architecture/` and rewrites its URL to `./data/guides/...`.
- Build and validation check every referenced media file on disk, every `symbols` anchor, and every `recipe` path.

### Frame dissections (`:::frame`)

Embed an interactive draw-by-draw frame dissection capture bundle stored under `docs/architecture/media/<guide-slug>/<capture-name>/`:

```markdown
:::frame media/scene-rendering-frame-anatomy/li01-planet/frame.json
caption: Draws 95 to 98 add the atmosphere over Manhattan.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_planet.ini
stage: s03
:::
```

- Point `:::frame` to a `frame.json` file under `docs/architecture/` using a path relative to that directory.
- `caption:` (optional) displays a caption below the frame viewer.
- `recipe:` (optional) names a repository-relative capture scenario or script path, validated to exist on disk.
- `stage:` (optional) selects the initially active stage id; the generator verifies that the id exists in `stages`.
- Validation requires `kind` to be `"fl-frame-capture"` and `schemaVersion` to be `1`. The counts in `capture.drawCount` and `capture.stageCount` must match `draws` and `stages`. Paths for `capture.final`, non-null `capture.assemblyVideo`, each `stage.image` and every `draw.thumb` and `draw.mask` must point to existing files inside the bundle. All paths in `frame.json` must be relative and omit host drive letters.
- The generator resolves stack frame `function` names and stage `dominantCallers` against the symbol index. It can fall back to `file` and `line`. It copies assets to `guides/`, adds `symbolId` links to the output copy of `frame.json` and links each symbol back to the guide. Source files stay unchanged.

## Article template

Use headings that identify the subject in the table of contents, such as **Ship configuration keys** or **Client update timing**. Open with a concrete example and explain the result. If the decomp changes the outcome, describe the original behaviour first. Use level-two and level-three headings for sections that belong in the Explorer outline. The outline follows the active heading and stays available above the article on narrow screens.

- Identify the participating modules and processes.
- Show control and data flow with a Mermaid diagram linked to symbols.
- Link key classes and files and use `:::excerpt` for relevant code paths.
- Put configuration keys beside the behaviour they control. Use a table when it helps readers compare options.
- In a comparison, identify the changed variable and any test-only settings. Use captions to point out visible evidence. Keep capture commands in the linked recipe unless the reader needs them to run an experiment.
- Link to the relevant source or reference at the point of use. Avoid closing lists that repeat those links or summarise each section again.
- Document differences from the original, including applicable `decomp_extended.ini` switches and links to `docs/deviations.md` or `docs/retail_bugs_fixed.md`.

### Prose rules

All guides follow the repository's documentation style:

- Use the present tense. Name the component that performs an action and explain the result. Define unfamiliar game terms when they first appear.
- State facts with their condition and effect ("When `flags` contains `NO_DYNAMICS`, `Update` skips waking the controller").
- Omit narrative framing, rhetorical questions and praise. Introduce a change by explaining how the original game behaved and what a player or modder will notice.
- Do not write history, dates, or how a fact was discovered.
- Refer to symbols by their current names in `src/`. Mention original names or addresses only when stating what the original binary does.

## Validating guides

Before committing a guide change, validate all guides without rebuilding the web application:

```powershell
python -m tools.explorer.generator validate-guides
```

The command exits with code 0 when every front-matter symbol, inline `[[...]]` link, `:::excerpt` block, `:::media` block, `:::frame` bundle, inline image, `recipe:` path, and Mermaid `%% anchor` resolves without error.
