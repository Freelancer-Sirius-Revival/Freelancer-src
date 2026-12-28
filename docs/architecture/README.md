# Architecture guides

This page describes how to write and check a guide in `docs/architecture/`. The [Code Explorer](../../tools/explorer/README.md) shows the guides together with generated modules, files, symbols, class hierarchies, cross-references, INI keys and original addresses.

Link code by symbol name or repository path. The build checks each reference against the current source and reports missing symbols, files and excerpt patterns.

## Guide format

Each guide is a Markdown file `docs/architecture/<slug>.md` with YAML front matter:

```yaml
---
title: Engine equipment and cruise state
summary: How CEEngine attaches to a ship, registers as a physics controller, and applies normal and cruise thrust.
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
- `summary`: one sentence shown on the guide index page. It states what the guide documents. It is not an invitation ("Trace ...", "See why ...").
- `tags`: topics used to filter guides. Pick two or three from the guide index when possible. Reuse the spelling and capitalisation so related guides appear together.
- `audience`: list containing one or more of `contributors`, `modders`.
- `symbols`: list of primary symbol anchors this article explains. Each entry is validated against the extracted model and linked on the symbol page.
- `cover` (optional): relative image path under `docs/architecture/` (for example `media/<slug>/cover.svg`), the 16:9 picture of the card on the Guides index. For a new guide, copy [the ship guide cover](media/ship-anatomy/cover.svg): a tinted screenshot with a grid, corner brackets, the topic and one simple drawing of the subject with at most four words of 22 px or more. Change the SVG IDs, the topic, the colour and the drawing. `python -I tools/explorer/cover_picture.py <cover.svg> <picture.jpg>` puts the screenshot in: a JPEG of 960 × 540 pixels without labels. Colours: ships and equipment `#ffb347`, space `#5cc8ff`, multiplayer `#ffe066`, bases and missions `#ff8f6b`, NPCs and developer tools `#4fd19b`, rendering and effects `#b69cff`, architecture `#d5e4f5`.
- `schematic` (optional): relative image path of the drawing above the text of the guide. For a new guide, copy [the ship guide schematic](media/ship-anatomy/schematic.svg). Keep the 640 × 360 grid, corner brackets, header and footer. Update the SVG IDs, category, module names and footer, then draw the central schematic. Put screenshots in the article.
- `depends_on` (optional): list of guide slugs a reader should read first.
- `pipeline_test` (optional, default `false`): marks a placeholder guide used only to exercise the build pipeline.

### Inline symbol and file links

Refer to a symbol or file in prose with double brackets:

- `[[CShip::SetTarget]]` renders as a link to the symbol page for `CShip::SetTarget`.
- `[[CShip::SetTarget|SetTarget]]` uses a shorter display label while still validating `CShip::SetTarget`.
- `[[Common::CShip]]` disambiguates a symbol name that exists in more than one module.
- `[[src/Game/Common/Equipment/EEngine.cpp]]` renders as a link to the file view.

### Links to other pages

- `[text](#/guide/<slug>)` links to a guide and `[text](#/guide/<slug>?section=<heading-slug>)` to one of its sections. The heading slug is the heading in lower case, with one `-` for each group of characters that are not letters or digits.
- `[text](#/atlas/<subject>)`, `[text](#/trail/<slug>)` and `[text](#/tree/<slug>)` link to pages of `docs/atlas`.
- Links to other documentation files are relative paths, for example `[Deviations](../deviations.md)`.

The validator does not check links that start with `#/`.

### Code excerpts by symbol

Embed live source code from the repository with a `:::excerpt` block:

```markdown
:::excerpt CEEngine::CEEngine
from: BuildNozzleHPName
to: EnableController
caption: Exhaust nozzle enumeration and initial activation in CEEngine::CEEngine
:::
```

- The target after `:::excerpt` is a symbol anchor (function, method, constructor, class, struct, enum) or a repository-relative file path. The path can also name an `.ini` or `.rc` file outside the projects, for example an example mod of the test harness; the block then links to the file on GitHub.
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

A fenced `mission-branch` block embeds a distance slider and a watched trigger's state selector. See [Mission controllers, triggers and campaign progression](mission-scripting.md) for a complete example. Use three decoded `[Trigger]` sections with the original key spelling.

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

### Bugs of the original game

Describe a bug of the original game that the decomp fixes in a quote that starts with a fixed label and the IDs of its rows in [the list of fixed bugs](../retail_bugs_fixed.md):

```markdown
> **Original bug, fixed in the decomp:** [CO-041](../retail_bugs_fixed.md#co-041)
>
> An explosion that reaches a planet or sun does not hit it, except near the centre of the system.
```

- The Explorer shows the quote as a box with a bug icon, and every link whose text is a bug ID with a small icon. The validator checks the label, the IDs and the links.
- The quote describes the original behaviour in the present tense. Add a sentence with "In the decomp" only when the fixed behaviour is not obvious or a setting restores the original.
- Several bugs of one passage share a quote with the label "Original bugs, fixed in the decomp:". Give each one a list item that starts with its ID.
- Mention a bug where it helps the reader to understand the subject of the section. A guide does not have to name every bug of its code.
- For crashes that have no ID, link to the [crash offsets](../crash_offsets.md) in the label: `[crash offsets](../crash_offsets.md)`.
- In a trail of `docs/atlas`, link to `#/doc/docs/retail_bugs_fixed.md?section=co-041`.

## Article template

A guide states at the start what it documents and why. It gives the rule or mechanism first, then the stock data, then an example or capture as evidence.

- Start with a `## Scope` section: what the guide documents and which code and data it covers. The `audience` of the front matter says who it is for. Name the bugs with a section of their own and the decomp differences there.
- Do not open with a scene or a test result. Do not hold back the cause for a later sentence ("that explains why ...") or the subject for the last section.
- Use headings that state the content of the section, such as **GA-054: population exclusion spheres have no system ID** or **Listing conditions in NNItemFilterMode**. Use level-two and level-three headings for sections that belong in the Explorer outline. The outline follows the active heading and stays available above the article on narrow screens.
- A bug section has this order: original behaviour and effect in the [quote for bugs](#bugs-of-the-original-game), fix, test capture.
- A guide documents what exists. Proposals for features that are not built do not belong in a guide.
- Do not append a topic that is unrelated to the guide's subject as a last section.
- Identify the participating modules and processes.
- Show control and data flow with a Mermaid diagram linked to symbols.
- Link key classes and files and use `:::excerpt` for relevant code paths.
- Put configuration keys beside the behaviour they control. Use a table when it helps readers compare options.
- In a comparison, identify the changed variable and any test-only settings. Use captions to point out visible evidence. Keep capture commands in the linked recipe unless the reader needs them to run an experiment.
- Link to the relevant source or reference at the point of use. Avoid closing lists that repeat those links or summarise each section again.
- Document differences from the original, including applicable `decomp_extended.ini` switches and links to `docs/deviations.md` or `docs/retail_bugs_fixed.md`.

### Prose rules

Write as an engineer states a fact to a colleague who knows Freelancer and reads C++.

- Use the project's words: "bug", "server-side", "always active", "original", "rebuilt". Use one term per thing. Do not vary a term for style and do not invent a plain-language synonym for an identifier.
- Name a property directly ("Both fixes are server-side only"). Do not describe it through behaviour or an absence ("Both fixes run on the server and have no setting").
- Write the shortest accurate statement. One fact, or one cause with its effect, is one sentence joined by "so" or "because", not a chain of short sentences.
- Leave out what the reader already knows or can read in the linked code. Give implementation detail such as record sizes or field lists only when the point depends on it.
- A definition or claim covers every case in its scope, or it is not written. Define a term only when the reader needs the definition.
- Make the function, INI section or key the subject and use the verb for what it does: reads, stores, compares, returns, sends, skips. Do not use figurative verbs ("comes from", "sits on", "lives in", "drives") or personify a component ("the dealer refuses").
- State facts with their condition and effect ("When `flags` contains `NO_DYNAMICS`, `Update` skips waking the controller"). Give the condition in place of a bare "cannot", "only" or "never".
- Use the present tense. State test results as facts with their numbers in a table. Do not narrate a test ("in a separate test ...").
- Omit narrative framing, rhetorical questions, praise and summary sentences around the facts.
- Do not write history, dates, or how a fact was discovered.
- Refer to symbols by their current names in `src/`. Mention original names or addresses only when stating what the original binary does.
- Use bold only for a term at its definition.

Check each sentence: would a contributor miss it if it were deleted, and is this the shortest correct way to say it?

## Validating guides

Before committing a guide change, validate all guides without rebuilding the web application:

```powershell
python -m tools.explorer.generator validate-guides
```

The command exits with code 0 when every front-matter symbol, inline `[[...]]` link, `:::excerpt` block, `:::media` block, `:::frame` bundle, inline image, `recipe:` path, and Mermaid `%% anchor` resolves without error.
