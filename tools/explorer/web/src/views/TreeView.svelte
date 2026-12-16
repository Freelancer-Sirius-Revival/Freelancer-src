<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import DiagramViewport from '../components/DiagramViewport.svelte';
  import Icon from '../components/Icon.svelte';
  import { atlasInline, atlasMarkdown, flattenTree, layoutTree } from '../lib/atlas';
  import { loadAtlasTree } from '../lib/data';
  import { navigate, subjectHref, symbolHref } from '../lib/router';
  import type { AtlasTree } from '../lib/types';

  let { slug }: { slug: string } = $props();

  const NODE_W = 270;
  const NODE_H = 100;
  const GAP_X = 40;
  const GAP_Y = 12;

  let tree = $state<AtlasTree | null>(null);
  let error = $state<string | null>(null);

  $effect(() => {
    const target = slug;
    tree = null;
    error = null;
    let cancelled = false;
    loadAtlasTree(target)
      .then((d) => { if (!cancelled) tree = d; })
      .catch((e) => { if (!cancelled) error = e instanceof Error ? e.message : String(e); });
    return () => { cancelled = true; };
  });

  let layout = $derived(tree ? layoutTree(tree.root, NODE_W, NODE_H, GAP_X, GAP_Y) : null);
  let outline = $derived(tree ? flattenTree(tree.root) : []);
  let firstSubject = $derived(tree?.subjects[0]);

  function edgePath(px: number, py: number, cx: number, cy: number): string {
    const x1 = px + NODE_W;
    const y1 = py + NODE_H / 2;
    const x2 = cx;
    const y2 = cy + NODE_H / 2;
    const mid = x1 + GAP_X / 2;
    return `M${x1} ${y1} H${mid} V${y2} H${x2}`;
  }

  // A click anywhere on a node opens the class; links inside the note keep their own target.
  function openNode(e: MouseEvent, symbolId: string) {
    if ((e.target as HTMLElement | null)?.closest('a')) return;
    navigate({ view: 'symbol', symbolId });
  }

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/atlas" class="crumb-icon"><Icon name="atlas" /> Systems</a>
  {#if firstSubject}
    <span class="sep">/</span>
    <a href={subjectHref(firstSubject.slug)} class="crumb-icon"><Icon name={firstSubject.icon} /> {firstSubject.title}</a>
  {/if}
  <span class="sep">/</span>
  <span class="crumb-icon current"><Icon name="tree" /> {tree?.title ?? slug}</span>
</PageHeader>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !tree || !layout}
  <p class="muted">Loading class hierarchy…</p>
{:else}
  <section class="card hud head">
    <div class="card-body head-body">
      <span class="head-icon"><Icon name={tree.icon} size={48} /></span>
      <div class="head-text">
        <span class="eyebrow amber">Class hierarchy · {tree.nodeCount} classes</span>
        <h1 bind:this={pageTitle} tabindex="-1" class="page-title">{tree.title}</h1>
        {#if tree.intro}<div class="intro prose">{@html atlasMarkdown(tree.intro)}</div>{/if}
        <p class="hint faint">Select a class to open its definition and references.</p>
      </div>
    </div>
  </section>

  <section class="card diagram-card">
    <DiagramViewport size={layout} startAtActualSize>
      {#snippet children(scale)}
        <div class="diagram" style:transform={`scale(${scale})`}>
          <svg class="edges" width={layout.width} height={layout.height} aria-hidden="true">
            {#each layout.nodes as n}
              {#if n.parent}
                <path d={edgePath(n.parent.x, n.parent.y, n.x, n.y)} />
              {/if}
            {/each}
          </svg>
          {#each layout.nodes as n}
            <!-- svelte-ignore a11y_click_events_have_key_events -->
            <!-- svelte-ignore a11y_no_static_element_interactions -->
            <div
              class="node"
              class:root={n.depth === 0}
              style="left: {n.x}px; top: {n.y}px; width: {NODE_W}px; height: {NODE_H}px;"
              onclick={(e) => openNode(e, n.node.symbolId)}
            >
              <div class="node-head">
                <span class="node-icon"><Icon name={n.node.icon} size={18} /></span>
                <a class="node-name mono" href={symbolHref(n.node.symbolId)} title={n.node.qualifiedName}>{n.node.name}</a>
                <span class="node-module">{n.node.module}</span>
              </div>
              <div class="node-note prose">
                {#if n.node.note}{@html atlasInline(n.node.note)}{:else}<span class="faint">No note yet.</span>{/if}
              </div>
            </div>
          {/each}
        </div>
      {/snippet}
    </DiagramViewport>
  </section>

  <details class="card outline-card">
    <summary>Class outline ({tree.nodeCount})</summary>
    <ul class="outline">
      {#each outline as item}
        <li style="--depth: {item.depth};">
          <div class="outline-head">
            <span class="node-icon"><Icon name={item.node.icon} size={16} /></span>
            <a class="mono" href={symbolHref(item.node.symbolId)}>{item.node.name}</a>
            <span class="node-module">{item.node.module}</span>
          </div>
          {#if item.node.note}<div class="outline-note prose">{@html atlasInline(item.node.note)}</div>{/if}
        </li>
      {/each}
    </ul>
  </details>

  <p class="source faint mono">Notes written in {tree.sourcePath}</p>
{/if}

<style>
  .crumb-icon {
    display: inline-flex;
    align-items: center;
    gap: 0.4rem;
  }
  .crumb-icon.current {
    color: var(--text);
  }
  .head {
    margin-bottom: 1.5rem;
  }
  .head-body {
    display: flex;
    gap: 1.4rem;
    align-items: flex-start;
  }
  .head-icon {
    display: inline-flex;
    padding: 8px;
    color: var(--accent);
    border: 1px solid var(--border-strong);
    background: var(--bg-muted);
    --icon-stroke: 1.75px;
  }
  @media (max-width: 640px) {
    .head-icon {
      display: none;
    }
  }
  .page-title {
    margin: 0.35rem 0 0.4rem;
    font-size: var(--fs-title);
  }
  .intro {
    max-width: 46em;
    color: var(--text-lead);
    font-size: var(--fs-lead);
    line-height: var(--lh-prose);
  }
  .intro :global(p) {
    margin: 0.3rem 0 0;
  }
  .hint {
    margin: 0.6rem 0 0;
    font-size: var(--fs-sm);
  }
  .diagram {
    position: relative;
    transform-origin: top left;
  }
  .edges {
    position: absolute;
    inset: 0;
    overflow: visible;
  }
  .edges path {
    fill: none;
    stroke: var(--graph-edge);
    stroke-width: 1.25;
  }
  .node {
    position: absolute;
    display: flex;
    flex-direction: column;
    gap: 0.3rem;
    padding: 0.5rem 0.7rem;
    background: var(--bg-elev);
    border: 1px solid var(--border-strong);
    cursor: pointer;
    overflow: hidden;
  }
  .node:hover {
    border-color: var(--accent);
    background: var(--bg-muted);
  }
  .node.root {
    border-color: var(--accent);
    box-shadow: inset 3px 0 0 var(--amber);
  }
  .node-head,
  .outline-head {
    display: flex;
    align-items: center;
    gap: 0.45rem;
    min-width: 0;
  }
  .node-icon {
    color: var(--accent);
    display: inline-flex;
  }
  .node-name {
    font-weight: 600;
    font-size: var(--fs-sm);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    min-width: 0;
  }
  .node-module {
    margin-left: auto;
    font-size: var(--fs-2xs);
    color: var(--text-faint);
    white-space: nowrap;
  }
  .node-note {
    font-size: var(--fs-xs);
    line-height: 1.35;
    color: var(--text-lead);
    display: -webkit-box;
    -webkit-line-clamp: 3;
    line-clamp: 3;
    -webkit-box-orient: vertical;
    overflow: hidden;
  }
  .prose :global(code) {
    font-family: var(--font-mono);
    font-size: 0.92em;
    color: var(--code-literal);
  }
  .prose :global(a code) {
    color: var(--code-link);
  }
  .outline-card {
    margin-top: 1rem;
  }
  .outline-card summary {
    padding: 0.6rem 1rem;
  }
  .outline {
    list-style: none;
    margin: 0;
    padding: 0.5rem 0;
  }
  .outline li {
    padding: 0.5rem 1rem 0.5rem calc(1rem + var(--depth) * 1.1rem);
    border-bottom: 1px solid var(--border-soft);
    background-image: linear-gradient(var(--border-strong), var(--border-strong));
    background-repeat: no-repeat;
    background-size: 1px 100%;
    background-position: calc(0.6rem + (var(--depth) - 1) * 1.1rem) 0;
  }
  .outline li[style='--depth: 0;'] {
    background-image: none;
  }
  .outline-head .mono {
    font-weight: 600;
    font-size: var(--fs-sm);
  }
  .outline-note {
    margin-top: 0.2rem;
    font-size: var(--fs-sm);
    color: var(--text-lead);
  }
  .source {
    margin: 1.25rem 0 0;
    font-size: var(--fs-xs);
  }
</style>
