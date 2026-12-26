<script lang="ts">
  import { tick } from 'svelte';
  import SourcePath from '../components/SourcePath.svelte';
  import { loadAtlasTrail, loadFileDetail, loadGuideDetail } from '../lib/data';
  import { guideHeadings } from '../lib/guide-headings';
  import { highlightCppLines, codeSpans } from '../lib/highlight';
  import { isRestoring } from '../lib/scroll-memory';
  import { fileHref, guideHref, moduleHref, subsystemHref, symbolHref, trailHref } from '../lib/router';
  import type { AtlasTrail, FileDetail, GuideDetail } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    filePath,
    highlightLine,
    highlightEndLine,
    fromGuide,
    fromSection,
    fromTrail,
    fromStep,
    theme,
  }: {
    filePath: string;
    highlightLine?: number;
    highlightEndLine?: number;
    /** Slug of the guide the file was opened from, and the id of its section. */
    fromGuide?: string;
    fromSection?: string;
    /** Slug of the atlas trail and the step the file was opened from. */
    fromTrail?: string;
    fromStep?: number;
    theme: Theme;
  } = $props();

  let detail = $state<FileDetail | null>(null);
  let highlightedLines = $state<string[]>([]);
  let error = $state<string | null>(null);
  let activeLine = $state<number | undefined>(undefined);
  let activeEndLine = $state<number | undefined>(undefined);
  let outlineFilter = $state('');
  // Narrow windows fold the outline into one bar above the code.
  let outlineOpen = $state(false);
  let sourceGuide = $state<GuideDetail | null>(null);

  $effect(() => {
    const slug = fromGuide;
    sourceGuide = null;
    if (!slug) return;
    let cancelled = false;
    loadGuideDetail(slug)
      .then((g) => {
        if (!cancelled) sourceGuide = g;
      })
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  });

  let sourceTrail = $state<AtlasTrail | null>(null);

  $effect(() => {
    const slug = fromTrail;
    sourceTrail = null;
    if (!slug) return;
    let cancelled = false;
    loadAtlasTrail(slug)
      .then((t) => {
        if (!cancelled) sourceTrail = t;
      })
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  });

  let sourceSection = $derived(
    sourceGuide && fromSection ? guideHeadings(sourceGuide).find((h) => h.id === fromSection) : undefined
  );
  let otherGuides = $derived((detail?.guides ?? []).filter((g) => g.slug !== fromGuide));

  let rangeField = $state<HTMLInputElement>();
  let rangeInput = $state('');
  let includedFilter = $state('');
  let includedBy = $derived(detail?.includedBy.filter(path =>
    path.toLowerCase().includes(includedFilter.trim().toLowerCase())) ?? []);

  function lineHref(line: number, end?: number): string {
    if (fromTrail) return fileHref(filePath, line, end, { trail: fromTrail, step: fromStep });
    return fileHref(filePath, line, end, fromGuide ? { guide: fromGuide, section: fromSection } : undefined);
  }

  $effect(() => {
    rangeField?.setCustomValidity('');
    rangeInput = highlightLine ? [highlightLine, highlightEndLine].filter(Boolean).join('-') : '';
    activeLine = highlightLine;
    activeEndLine = highlightEndLine;
  });

  $effect(() => {
    const targetPath = filePath;
    includedFilter = '';
    outlineFilter = '';
    outlineOpen = false;
    detail = null;
    highlightedLines = [];
    error = null;
    let cancelled = false;
    loadFileDetail(targetPath)
      .then((d) => {
        if (!cancelled) detail = d;
      })
      .catch((e) => {
        if (!cancelled) error = e instanceof Error ? e.message : String(e);
      });
    return () => {
      cancelled = true;
    };
  });

  $effect(() => {
    const d = detail;
    const t = theme;
    if (!d) return;
    let cancelled = false;
    highlightCppLines(d.content, t, codeSpans(d)).then((lines) => {
      if (cancelled) return;
      highlightedLines = lines;
    });
    return () => {
      cancelled = true;
    };
  });

  $effect(() => {
    const targetLine = activeLine;
    // Back and Forward restore the saved place instead (lib/scroll-memory.ts).
    if (targetLine && highlightedLines.length > 0 && !isRestoring()) {
      tick().then(() => {
        const el = document.getElementById(`L${targetLine}`);
        el?.scrollIntoView({ behavior: 'smooth', block: 'center' });
      });
    }
  });

  let filteredOutline = $derived.by(() => {
    if (!detail) return [];
    const q = outlineFilter.trim().toLowerCase();
    if (!q) return detail.outline;
    return detail.outline.filter((o) => o.name.toLowerCase().includes(q) || o.kind.toLowerCase().includes(q));
  });

  function jumpToLine(line: number, end = line) {
    const first = Math.min(line, end);
    const last = Math.max(line, end);
    const href = lineHref(first, last);
    if (location.hash === href) {
      document.getElementById('L' + first)?.scrollIntoView({ block: 'center' });
    } else {
      location.hash = href;
    }
  }

  function goToRange(input: HTMLInputElement) {
    const match = /^(\d+)(?:\s*-\s*(\d+))?$/.exec(rangeInput.trim());
    const first = Number(match?.[1]);
    const last = Number(match?.[2] ?? first);
    if (!detail || !first || !last || Math.max(first, last) > detail.lines) {
      input.setCustomValidity('Enter a line or range between 1 and ' + detail?.lines + '.');
      input.reportValidity();
      return;
    }
    jumpToLine(first, last);
  }
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  {#if detail}
    <span class="sep">/</span>
    <a href={moduleHref(detail.module)}>{detail.module}</a>
    {#if detail.subsystem}
      <span class="sep">/</span>
      <a href={subsystemHref(detail.module, detail.subsystem)}>{detail.subsystem}</a>
    {/if}
  {/if}
  <span class="sep">/</span>
  <span class="mono">{filePath.split('/').pop()}</span>
</div>

{#if error}
  <div class="notice-banner">{error.includes('HTTP 404') ? `This version has no file ${filePath}.` : error}</div>
{:else if !detail}
  <p class="muted">Loading {filePath}…</p>
{:else}
  <section class="card hud file-card">
    <div class="card-body">
      <div class="file-head">
        <div>
          <h1 class="mono" style="margin: 0 0 0.25rem; word-break: break-word;"><SourcePath path={detail.path} /></h1>
          <div class="muted">
            Module <a href={moduleHref(detail.module)} class="mono">{detail.module}</a>
            · {detail.lines.toLocaleString()} lines
            · {detail.outline.length} symbols in outline
            · {detail.spans.length.toLocaleString()} clickable symbol references
            {#if detail.externals?.length} · {detail.externals.length.toLocaleString()} external references{/if}
          </div>
        </div>
        <div style="display: flex; gap: 0.35rem; flex-wrap: wrap;">
          <span class="badge badge-neutral">{detail.isHeader ? 'header' : 'source'}</span>
          {#if detail.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
          {#if detail.retailOrigin}
            <span class="badge badge-exe mono">Retail origin: {detail.retailOrigin}</span>
          {/if}
        </div>
      </div>

      <div class="inc-grid">
        <details>
          <summary>Includes ({detail.includes.length})</summary>
          {#if detail.includes.length === 0}
            <p class="faint">No resolved src/ includes.</p>
          {:else}
            <ul class="inc-list">
              {#each detail.includes as inc}
                <li class="mono"><a href={fileHref(inc)}>{inc}</a></li>
              {/each}
            </ul>
          {/if}
        </details>

        <details>
          <summary>Included by ({detail.includedBy.length})</summary>
          {#if detail.includedBy.length === 0}
            <p class="faint">Not included by any other parsed src/ file.</p>
          {:else}
            {#if detail.includedBy.length > 10}
              <input class="input" type="search" aria-label="Filter including files"
                placeholder="Filter including files" bind:value={includedFilter} />
            {/if}
            <ul class="inc-list">
              {#each includedBy as inc}
                <li class="mono"><a href={fileHref(inc)}>{inc}</a></li>
              {:else}
                <li>No matching files.</li>
              {/each}
            </ul>
          {/if}
        </details>
      </div>
    </div>
  </section>

  {#if fromTrail}
    <div class="guide-strip">
      <a class="guide-back" href={trailHref(fromTrail, fromStep ?? 1)}>
        ← Back to the trail{#if sourceTrail}: {sourceTrail.title}, step {fromStep ?? 1} of {sourceTrail.steps.length}{/if}
      </a>
      {#if sourceTrail && (fromStep ?? 1) < sourceTrail.steps.length}
        <a class="chip guide-chip" href={trailHref(fromTrail, (fromStep ?? 1) + 1)}>Next step: {sourceTrail.steps[fromStep ?? 1].title.replace(/`/g, "")} →</a>
      {/if}
    </div>
  {/if}
  {#if fromGuide || otherGuides.length > 0}
    <div class="guide-strip">
      {#if fromGuide}
        <a class="guide-back" href={guideHref(fromGuide, fromSection)}>
          ← Back to the guide{#if sourceGuide}: {sourceGuide.title}{/if}{#if sourceSection}{` § ${sourceSection.text}`}{/if}
        </a>
      {/if}
      {#if otherGuides.length > 0}
        <span class="strip-label">{fromGuide ? 'Also explained in' : 'Explained in'}</span>
        {#each otherGuides as g}
          <a class="chip guide-chip" href={guideHref(g.slug)}>{g.title}</a>
        {/each}
      {/if}
    </div>
  {/if}

  <div class="file-layout">
    <aside class="card outline-card" class:open={outlineOpen}>
      <div class="card-header">
        <h2>Outline ({detail.outline.length})</h2>
        <button
          class="outline-toggle"
          onclick={() => { outlineOpen = !outlineOpen; }}
          aria-expanded={outlineOpen}
        >
          {outlineOpen ? '▴ Hide' : '▾ Show'}
        </button>
      </div>
      <div class="outline-search">
        <input class="input" style="width:100%;" type="search" placeholder="Filter outline..." bind:value={outlineFilter} />
      </div>
      <div class="outline-body">
        {#if filteredOutline.length === 0}
          <p class="faint" style="padding: 0.75rem;">No symbols in outline.</p>
        {:else}
          {#each filteredOutline as item}
            <div class="outline-row">
              <button class="line-jump mono faint" onclick={() => jumpToLine(item.line)} title="Jump to line {item.line}">
                :{item.line}
              </button>
              <span class="badge badge-neutral">{item.kind}</span>
              <a href={symbolHref(item.symbolId)} class="mono out-name" title={item.name}>
                {item.shortName}
              </a>
            </div>
          {/each}
        {/if}
      </div>
    </aside>

    <section class="card code-card">
      <div class="card-header code-head">
        <span class="mono code-path"><SourcePath path={detail.path} /></span>
        <span class="code-hint">Shift-click a second line to select a range</span>
        <form onsubmit={(e) => { e.preventDefault(); if (rangeField) goToRange(rangeField); }}>
          <input class="input mono" aria-label="Line number or range" placeholder="12-24"
            bind:this={rangeField} bind:value={rangeInput}
            oninput={(e) => e.currentTarget.setCustomValidity('')} />
          <button class="btn" type="submit">Go</button>
        </form>
      </div>
      <div class="code-scroll">
        {#if highlightedLines.length === 0}
          <p class="muted" style="padding: 1rem 1.5rem;">Highlighting source…</p>
        {:else}
          <table class="code-table">
            <tbody>
              {#each highlightedLines as html, idx}
                {@const ln = idx + 1}
                {@const isHighlighted = Boolean(activeLine && ln >= activeLine && ln <= (activeEndLine ?? activeLine))}
                <tr id="L{ln}" class:highlighted={isHighlighted}>
                  <td class="ln">
                    <a href={lineHref(ln)} title="Shift-click to extend selection"
                      onclick={(e) => {
                        if (e.ctrlKey || e.metaKey || e.altKey) return;
                        e.preventDefault();
                        jumpToLine(ln, e.shiftKey ? activeLine : ln);
                      }}>{ln}</a>
                  </td>
                  <td class="code-line">{@html html || ' '}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        {/if}
      </div>
    </section>
  </div>
{/if}

<style>
  .file-head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 1rem;
    flex-wrap: wrap;
  }
  /* Compact file header, so that the code starts high on the page. */
  .file-card {
    margin-bottom: 1rem;
  }
  .file-card > .card-body {
    padding: 0.9rem 1.25rem;
  }
  .inc-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 0.5rem 1.5rem;
    margin-top: 0.6rem;
    padding-top: 0.5rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
  }
  @media (max-width: 560px) {
    .inc-grid {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .inc-grid summary {
    font-weight: 600;
    font-size: var(--fs-sm);
    color: var(--text-muted);
    min-height: 28px;
  }
  /* Way back to the guide the file was opened from, and the guides that cover the file. */
  .guide-strip {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem 0.75rem;
    margin: 0 0 1rem;
    padding: 0.6rem 1rem;
    background: var(--accent-soft);
    border-left: 3px solid var(--accent);
    font-size: var(--fs-body);
  }
  .guide-back {
    font-weight: 600;
  }
  .strip-label {
    color: var(--text-muted);
    font-weight: 600;
  }
  .guide-chip {
    font-family: var(--font-body);
    font-size: var(--fs-sm);
  }
  .inc-grid summary:hover {
    color: var(--text-heading);
  }
  .inc-list {
    list-style: none;
    padding: 0;
    margin: 0.4rem 0 0;
    max-height: 180px;
    overflow-y: auto;
    font-size: var(--fs-sm);
  }
  .inc-list li {
    padding: 0.12rem 0;
  }
  .file-layout {
    display: grid;
    grid-template-columns: 280px minmax(0, 1fr);
    gap: 1.5rem;
    align-items: start;
  }
  .outline-card {
    position: sticky;
    top: calc(var(--nav-height) + 15px);
    max-height: calc(100vh - var(--nav-height) - 35px);
    display: flex;
    flex-direction: column;
  }
  .outline-toggle {
    display: none;
    background: none;
    border: none;
    padding: 0;
    min-height: 28px;
    color: var(--accent-text);
    font: inherit;
    font-size: var(--fs-sm);
    cursor: pointer;
  }
  @media (max-width: 1020px) {
    .file-layout {
      grid-template-columns: minmax(0, 1fr);
      gap: 0.75rem;
    }
    .outline-card {
      position: relative;
      top: auto;
      max-height: 420px;
    }
    .outline-card .card-header {
      padding: 0.45rem 1rem;
      justify-content: flex-start;
    }
    .outline-card:not(.open) .card-header {
      border-bottom: none;
    }
    .outline-toggle {
      display: inline-flex;
      align-items: center;
    }
    .outline-card:not(.open) .outline-search,
    .outline-card:not(.open) .outline-body {
      display: none;
    }
  }
  .outline-search {
    padding: 0.6rem 0.9rem;
    border-bottom: 1px solid var(--border-soft);
  }
  .outline-body {
    overflow-y: auto;
    padding: 0.4rem 0.5rem;
  }
  .outline-row {
    display: flex;
    align-items: center;
    gap: 0.4rem;
    padding: 0.22rem 0.3rem;
    font-size: var(--fs-sm);
  }
  .outline-row:hover {
    background: var(--bg-hover);
  }
  .outline-row .badge {
    font-size: var(--fs-2xs);
    padding: 1px 6px;
  }
  .line-jump {
    background: none;
    border: none;
    padding: 0;
    cursor: pointer;
    font-size: var(--fs-xs);
    min-width: 40px;
    min-height: 22px;
    text-align: right;
  }
  .line-jump:hover {
    color: var(--accent-text);
  }
  .out-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  /* The code panel's header (path, line) stays below the navigation bar while the code scrolls. */
  .code-head {
    position: sticky;
    top: var(--nav-height);
    z-index: 5;
    padding: 0.55rem 1.25rem;
    background: var(--bg-elev);
    flex-wrap: nowrap;
  }
  .code-head form { display: flex; gap: .35rem; margin-left: auto; }
  .code-head input { width: 8em; }
  .inc-grid input { max-width: 100%; }
  .inc-list li { overflow-wrap: anywhere; }
  .code-path {
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    font-size: var(--fs-xs);
    color: var(--text);
  }
  .code-hint {
    margin-left: auto;
    font-size: var(--fs-xs);
    color: var(--text-faint);
    white-space: nowrap;
  }
  @media (max-width: 1020px) {
    .code-hint {
      display: none;
    }
    .code-head { padding: .4rem .6rem; }
  }
  .code-scroll {
    overflow-x: auto;
  }
  .ln a {
    color: inherit;
  }
</style>
