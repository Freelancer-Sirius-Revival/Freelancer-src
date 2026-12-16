<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import GuideTags from '../components/GuideTags.svelte';
  import { loadGuideDetail, loadGuidesIndex } from '../lib/data';
  import { guideHeadings } from '../lib/guide-headings';
  import { guideHref, guidesHref, type Route } from '../lib/router';
  import type { GuideDetail, GuideIndexEntry } from '../lib/types';

  let { route }: { route: Extract<Route, { view: 'guides' }> } = $props();
  let search = $derived(route.query ?? '');

  // Keep the search on Back without adding a history entry for each keystroke.
  function setSearch(value: string) {
    search = value;
    history.replaceState(history.state, '', guidesHref(route.tag, value));
  }

  type DescribedGuide = GuideIndexEntry & {
    preview: string | null;
    sections: { id: string; text: string; depth: number }[];
    names: string[];
  };

  function fromIndex(entry: GuideIndexEntry, guide?: GuideDetail | null): DescribedGuide {
    const blocks = guide?.blocks ?? [];
    const fallbackMedia = blocks.find(b => b.type === 'media' && b.mediaKind === 'image');
    return {
      ...entry,
      preview: entry.cover ?? (fallbackMedia?.type === 'media' ? fallbackMedia.src : null),
      sections: guide ? guideHeadings(guide) : [],
      names: guide?.linkedSymbols ?? entry.symbols,
      tags: entry.tags ?? [],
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
    const q = search.trim();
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

  let tags = $derived([...new Set(entries?.flatMap(g => g.tags))].sort());
  let query = $derived(search.trim().toLowerCase());
  function matches(text: string) {
    return text.toLowerCase().includes(query);
  }
  let results = $derived((entries ?? [])
    .filter(g => !route.tag || g.tags.includes(route.tag))
    .map(g => ({
      ...g,
      headings: query ? g.sections.filter(h => matches(h.text)) : [],
      symbolsFound: query ? g.names.filter(matches) : [],
    }))
    .filter(g => matches(g.title) || matches(g.summary) || g.tags.some(matches) || g.headings.length || g.symbolsFound.length));

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>Guides{#if route.tag} &middot; {route.tag}{/if}</span>
</PageHeader>

<section class="card card-body hud">
  <div class="controls">
    <h1 bind:this={pageTitle} tabindex="-1">Architecture guides</h1>
    <input class="input" type="search" value={search} oninput={event => setSearch(event.currentTarget.value)}
      placeholder="Find a guide, tag, section or symbol" aria-label="Find a guide, tag, section or symbol" />
  </div>
  {#if tags.length}
    <nav aria-label="Filter guides by tag">
      <a class="btn" class:active={!route.tag} aria-current={!route.tag ? 'true' : undefined}
        href={guidesHref(undefined, search)}>All</a>
      {#each tags as tag}
        <a class="btn" class:active={route.tag === tag} aria-current={route.tag === tag ? 'true' : undefined}
          href={guidesHref(tag, search)}>{tag}</a>
      {/each}
    </nav>
  {/if}
</section>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !entries}
  <p class="muted">Loading guides…</p>
{:else}
  <div class="status muted" role="status">
    {results.length} of {entries.length} guides
    {#if search || route.tag}
      <a class="btn" href="#/guides">Clear filters</a>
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
        <footer>
          <GuideTags tags={g.tags} selected={route.tag} />
        </footer>
      </article>
    {/each}
  </div>
  {/if}
{/if}

<style>
  h1 { margin: 0; font-size: var(--fs-title); }
  .controls, .status, nav { display: flex; flex-wrap: wrap; align-items: center; gap: .5rem; }
  .controls { justify-content: space-between; }
  input { width: min(100%, 24rem); }
  nav { margin-top: 1rem; gap: .4rem; }
  nav a { font-size: var(--fs-sm); padding: 0 .7rem; }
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
  footer { padding: .8rem 1.15rem; border-top: 1px solid var(--border-soft); }
  .matches { font-size: var(--fs-sm); }
</style>
