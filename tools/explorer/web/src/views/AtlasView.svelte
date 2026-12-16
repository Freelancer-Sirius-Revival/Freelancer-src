<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import Icon from '../components/Icon.svelte';
  import { loadAtlasIndex } from '../lib/data';
  import { subjectHref, trailHref, treeHref } from '../lib/router';
  import type { AtlasIndex } from '../lib/types';

  let index = $state<AtlasIndex | null>(null);
  let error = $state<string | null>(null);

  let search = $state('');
  let query = $derived(search.trim().toLowerCase());
  function matches(...fields: string[]) {
    return fields.some(field => field.toLowerCase().includes(query));
  }
  let subjects = $derived(index?.subjects.filter(s => matches(s.title, s.summary)) ?? []);
  let trails = $derived(index?.trails.filter(t => matches(t.title, t.summary, ...t.subjects.map(s => s.title))) ?? []);
  let trees = $derived(index?.trees.filter(t => matches(t.title, t.summary, t.rootName)) ?? []);

  $effect(() => {
    loadAtlasIndex()
      .then((d) => { index = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span class="crumb-icon"><Icon name="atlas" /> Game systems</span>
</PageHeader>

<section class="card hud head">
  <div class="card-body">
    <h1 bind:this={pageTitle} tabindex="-1" class="page-title">Game systems</h1>
    <input type="search" class="input" bind:value={search} aria-label="Filter game systems"
      placeholder="Find a system, execution trail or root class" />
  </div>
</section>

{#if index && !subjects.length && !trails.length && !trees.length}
  <p role="status">No matching systems. <button class="btn" onclick={() => { search = ''; }}>Clear search</button></p>
{/if}

{#if error}
  <div class="notice-banner">Could not load game systems: {error}. Run <code>python -m tools.explorer.generator extract</code>.</div>
{:else if !index}
  <p class="muted">Loading game systems…</p>
{:else}
  {#if subjects.length}
    <h2 class="group-title" id="subjects">Systems</h2>
    <div class="tile-grid">
      {#each subjects as s}
        <a class="card tile" href={subjectHref(s.slug)}>
          <span class="tile-icon"><Icon name={s.icon} size={44} /></span>
          <span class="tile-text">
            <span class="tile-title">{s.title}</span>
            <span class="tile-summary">{s.summary}</span>
          </span>
        </a>
      {/each}
    </div>
  {/if}

  {#if trails.length}
    <h2 class="group-title" id="trails">Execution trails</h2>
    <div class="list-grid">
      {#each trails as t}
        <a class="card row-card" href={trailHref(t.slug)}>
          <span class="row-icon"><Icon name={t.icon} size={28} /></span>
          <span class="row-text">
            <span class="row-title">{t.title}</span>
            <span class="row-summary">{t.summary}</span>
            <span class="row-meta">
              <span class="badge badge-neutral">{t.stepCount} steps</span>
              {#each t.subjects as sub}
                <span class="badge badge-dll"><Icon name={sub.icon} size={13} />&nbsp;{sub.title}</span>
              {/each}
            </span>
          </span>
        </a>
      {/each}
    </div>
  {/if}

  {#if trees.length}
    <h2 class="group-title" id="trees">Class hierarchies</h2>
    <div class="list-grid">
      {#each trees as t}
        <a class="card row-card" href={treeHref(t.slug)}>
          <span class="row-icon"><Icon name={t.icon} size={28} /></span>
          <span class="row-text">
            <span class="row-title">{t.title}</span>
            <span class="row-summary">{t.summary}</span>
            <span class="row-meta">
              <span class="badge badge-neutral mono">{t.rootName}</span>
              <span class="badge badge-neutral">{t.nodeCount} classes</span>
            </span>
          </span>
        </a>
      {/each}
    </div>
  {/if}
{/if}

<style>
  .head input { width: min(100%, 32rem); }
  .head {
    margin-bottom: 2rem;
  }
  .page-title {
    margin: 0.35rem 0 0.5rem;
    font-size: var(--fs-title);
  }
  .crumb-icon {
    display: inline-flex;
    align-items: center;
    gap: 0.4rem;
    color: var(--text);
  }
  .group-title {
    margin: 2.25rem 0 0.4rem;
    font-size: var(--fs-guide-h2);
  }
  .group-title:first-of-type {
    margin-top: 0;
  }
  .tile-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, 300px), 1fr));
    gap: 1rem;
    margin-top: 0.9rem;
  }
  .tile {
    display: flex;
    gap: 1rem;
    align-items: flex-start;
    padding: 1.1rem 1.2rem;
    color: var(--text);
    transition: border-color 0.15s ease;
  }
  .tile:hover,
  .row-card:hover {
    text-decoration: none;
    color: var(--text);
    border-color: var(--accent);
  }
  .tile-icon {
    display: inline-flex;
    padding: 6px;
    color: var(--accent);
    border: 1px solid var(--border-strong);
    background: var(--bg-muted);
    --icon-stroke: 1.6px;
  }
  .tile:hover .tile-icon {
    border-color: var(--accent);
  }
  .tile-text,
  .row-text {
    display: flex;
    flex-direction: column;
    gap: 0.3rem;
    min-width: 0;
  }
  .tile-title,
  .row-title {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-h3);
    color: var(--text-heading);
    line-height: var(--lh-heading);
  }
  .tile:hover .tile-title,
  .row-card:hover .row-title {
    color: var(--accent-strong);
  }
  .tile-summary,
  .row-summary {
    color: var(--text-lead);
    font-size: var(--fs-sm);
  }
  .list-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, 440px), 1fr));
    gap: 1rem;
  }
  .row-card {
    display: flex;
    gap: 0.9rem;
    align-items: flex-start;
    padding: 1rem 1.2rem;
    color: var(--text);
  }
  .row-icon {
    color: var(--accent);
    padding-top: 2px;
  }
  .row-meta {
    display: flex;
    flex-wrap: wrap;
    gap: 0.35rem;
    margin-top: 0.25rem;
  }
</style>
