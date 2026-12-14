<script module lang="ts">
  // Keep the search when the reader returns from a guide.
  let filters = $state({ query: '', kind: 'All' });
</script>

<script lang="ts">
  import { loadGuideDetail, loadGuidesIndex } from '../lib/data';
  import { guideHeadings } from '../lib/guide-headings';
  import { guideHref } from '../lib/router';
  import type { GuideDetail, GuideIndexEntry } from '../lib/types';

  type DescribedGuide = GuideIndexEntry & {
    preview: string | null;
    sections: { id: string; text: string; depth: number }[];
    names: string[];
    formats: [string, number][];
  };

  function fromIndex(entry: GuideIndexEntry, guide?: GuideDetail | null): DescribedGuide {
    const blocks = guide?.blocks ?? [];
    const fallbackMedia = blocks.find(b => b.type === 'media' && b.mediaKind === 'image');
    const counts = guide
      ? {
          Diagrams: blocks.filter(b => b.type === 'mermaid' || b.type === 'mission-branch').length,
          Videos: blocks.filter(b => b.type === 'media' && b.mediaKind === 'video').length,
          Frames: blocks.filter(b => b.type === 'frame').length,
        }
      : {
          Diagrams: entry.counts?.diagrams ?? 0,
          Videos: entry.counts?.videos ?? 0,
          Frames: entry.counts?.frames ?? 0,
        };
    return {
      ...entry,
      preview: entry.cover ?? (fallbackMedia?.type === 'media' ? fallbackMedia.src : null),
      sections: guide ? guideHeadings(guide) : [],
      names: guide?.linkedSymbols ?? entry.symbols,
      formats: Object.entries(counts).filter(([, count]) => count > 0),
    };
  }

  let indexEntries = $state.raw<GuideIndexEntry[]>();
  let entries = $state.raw<DescribedGuide[]>();
  let detailsLoaded = $state(false);
  let error = $state('');

  $effect(() => {
    let cancelled = false;
    loadGuidesIndex()
      .then((index) => {
        if (cancelled) return;
        indexEntries = index.guides;
        entries = index.guides.map((e) => fromIndex(e));
      })
      .catch((e) => {
        if (!cancelled) error = String(e);
      });
    return () => { cancelled = true; };
  });

  // Lazily fetch guide details only when the user types a search query so headings & all symbols match.
  $effect(() => {
    const q = filters.query.trim();
    const list = indexEntries;
    if (!q || !list || detailsLoaded) return;
    let cancelled = false;
    Promise.all(list.map((e) => loadGuideDetail(e.slug).catch(() => null))).then((details) => {
      if (cancelled) return;
      entries = list.map((e, i) => fromIndex(e, details[i]));
      detailsLoaded = true;
    });
    return () => { cancelled = true; };
  });

  let query = $derived(filters.query.trim().toLowerCase());
  function matches(text: string) {
    return text.toLowerCase().includes(query);
  }
  let results = $derived((entries ?? [])
    .filter(g => filters.kind === 'All' || g.formats.some(([kind]) => kind === filters.kind))
    .map(g => ({
      ...g,
      headings: query ? g.sections.filter(h => matches(h.text)) : [],
      symbolsFound: query ? g.names.filter(matches) : [],
    }))
    .filter(g => matches(g.title) || matches(g.summary) || g.headings.length || g.symbolsFound.length));
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>Guides</span>
</div>

<section class="card card-body hud">
  <h1>Architecture guides</h1>
  <div class="controls">
    <input class="input" type="search" bind:value={filters.query}
      placeholder="Find a guide, section or symbol" aria-label="Find a guide, section or symbol" />
    {#each ['All', 'Diagrams', 'Videos', 'Frames'] as kind}
      <button class="btn" class:active={filters.kind === kind} aria-pressed={filters.kind === kind}
        onclick={() => { filters.kind = kind; }}>{kind}</button>
    {/each}
  </div>
</section>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !entries}
  <p class="muted">Loading guides…</p>
{:else}
  <div class="status muted" role="status">
    {results.length} of {entries.length} guides
    {#if filters.query || filters.kind !== 'All'}
      <button class="btn" onclick={() => { filters.query = ''; filters.kind = 'All'; }}>Clear filters</button>
    {/if}
  </div>
  {#if results.length === 0}
    <p class="muted">No matching guides.</p>
  {:else}
  <div class="guide-grid">
    {#each results as g (g.slug)}
      <article class="card">
        <a href={guideHref(g.slug)}>
          {#if g.preview}
            <img src="./data/guides/{g.preview}" alt="" loading="lazy" />
          {/if}
          <div class="description">
            <h2>{g.title}</h2>
            <p>{g.summary}</p>
          </div>
        </a>
        {#if g.headings.length || g.symbolsFound.length}
          <div class="matches">
            {#each g.headings.slice(0, 3) as h}
              <a href={guideHref(g.slug, h.id)}>{h.text}</a>
            {/each}
            {#each g.symbolsFound.slice(0, 2) as name}
              <span class="mono">{name}</span>
            {/each}
          </div>
        {/if}
        <footer class="muted">
          <span>{g.symbolCount} symbols</span>
          {#each g.formats as [kind, count]}
            <span>{count} {(count === 1 ? kind.slice(0, -1) : kind).toLowerCase()}</span>
          {/each}
        </footer>
      </article>
    {/each}
  </div>
  {/if}
{/if}

<style>
  h1 { margin: 0 0 1rem; font-size: var(--fs-title); }
  .controls, .status, footer { display: flex; flex-wrap: wrap; align-items: center; gap: .5rem; }
  input { flex: 1 1 18rem; min-width: 0; }
  .status { min-height: 3.75rem; justify-content: space-between; }
  .guide-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, 340px), 1fr));
    gap: 1.25rem;
  }
  article { display: flex; flex-direction: column; overflow: hidden; }
  article:hover, article:focus-within { border-color: var(--accent); }
  article > a { flex: 1; color: var(--text); text-decoration: none; }
  img { display: block; width: 100%; aspect-ratio: 16 / 9; object-fit: contain; background: var(--bg-muted); border-bottom: 1px solid var(--border-soft); }
  .description { padding: 1.15rem; }
  h2 { margin: 0 0 .5rem; font-size: var(--fs-h2); }
  a:hover h2 { color: var(--accent-strong); }
  p { color: var(--text-lead); margin: 0; }
  .matches { display: grid; gap: .35rem; padding: 0 1.15rem 1rem; overflow-wrap: anywhere; }
  footer { padding: .8rem 1.15rem; gap: .3rem 1rem; border-top: 1px solid var(--border-soft); }
  footer, .matches { font-size: var(--fs-sm); }
</style>
