<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import Icon from '../components/Icon.svelte';
  import { atlasInline, atlasMarkdown, refHref, refIcon } from '../lib/atlas';
  import { loadAtlasSubject, loadIniBrowserIndex } from '../lib/data';
  import { hasSection, iniFileFor } from '../lib/ini';
  import { guideHref, iniHref, iniSearchHref, moduleHref, routeToHash, trailHref, treeHref } from '../lib/router';
  import type { AtlasSubject, IniBrowserIndex } from '../lib/types';

  let { slug }: { slug: string } = $props();

  let subject = $state<AtlasSubject | null>(null);
  let error = $state<string | null>(null);

  $effect(() => {
    const target = slug;
    subject = null;
    error = null;
    let cancelled = false;
    loadAtlasSubject(target)
      .then((d) => { if (!cancelled) subject = d; })
      .catch((e) => { if (!cancelled) error = e instanceof Error ? e.message : String(e); });
    return () => { cancelled = true; };
  });

  let iniIndex = $state.raw<IniBrowserIndex>();
  // The data of a release without the INI browser has no such index.
  loadIniBrowserIndex().then((d) => { iniIndex = d; }).catch(() => {});

  type DataFile = AtlasSubject['dataFiles'][number];

  function iniFile(df: DataFile) {
    return iniIndex && iniFileFor(iniIndex, df.path, df.sections.map((s) => s.name));
  }

  /** The section in the INI browser, or the list of its readers when the browser does not have it. */
  function sectionHref(df: DataFile, { name, id }: DataFile['sections'][number]): string {
    const file = iniFile(df);
    if (file && hasSection(file, name)) return iniHref(file.id, name);
    if (iniIndex?.topics.some((t) => t.files.some((f) => hasSection(f, name)))) return iniSearchHref(`[${name}]`);
    return routeToHash({ view: 'search', query: `[${name}]`, tab: 'ini', ini: id });
  }

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/atlas" class="crumb-icon"><Icon name="atlas" /> Systems</a>
  <span class="sep">/</span>
  <span class="crumb-icon">
    {#if subject}<Icon name={subject.icon} />{/if}
    {subject?.title ?? slug}
  </span>
</PageHeader>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !subject}
  <p class="muted">Loading system…</p>
{:else}
  <section class="card hud head">
    <div class="card-body head-body">
      <span class="head-icon"><Icon name={subject.icon} size={64} /></span>
      <div class="head-text">
        <span class="eyebrow amber">Game system</span>
        <h1 bind:this={pageTitle} tabindex="-1" class="page-title">{subject.title}</h1>
        <div class="intro prose">{@html atlasMarkdown(subject.intro)}</div>
      </div>
    </div>
  </section>

  <div class="subject-grid">
    <section class="card start-card">
      <div class="card-header"><h2>Entry points</h2></div>
      <ol class="start-list">
        {#each subject.startHere as ref, i}
          <li>
            <span class="start-num">{i + 1}</span>
            <span class="start-icon"><Icon name={refIcon(ref)} size={20} /></span>
            <div class="start-text">
              <div class="start-name">
                <a class="mono" href={refHref(ref)}>{ref.name}</a>
                {#if ref.module}<a class="badge badge-neutral mono" href={moduleHref(ref.module)}>{ref.module}</a>{/if}
              </div>
              <div class="start-note prose">{@html atlasInline(ref.note)}</div>
            </div>
          </li>
        {/each}
      </ol>
    </section>

    <div class="side-col">
      {#if subject.places.length > 0}
        <section class="card">
          <div class="card-header"><h2>Modules</h2></div>
          <ul class="place-list">
            {#each subject.places as place}
              <li>
                <a class="chip" href={moduleHref(place.module)}><Icon name="module" size={14} />&nbsp;{place.module}</a>
                <span class="prose">{@html atlasInline(place.text)}</span>
              </li>
            {/each}
          </ul>
        </section>
      {/if}

      {#if subject.dataFiles.length > 0}
        <section class="card">
          <div class="card-header">
            <h2>Data files</h2>
            {#if iniIndex}<a href="#/ini">All INI files</a>{/if}
          </div>
          <ul class="data-list">
            {#each subject.dataFiles as df}
              {@const file = iniFile(df)}
              <li>
                <div class="data-head">
                  <Icon name="data" size={16} />
                  {#if file}
                    <a class="mono data-path" href={iniHref(file.id)}>{df.path}</a>
                  {:else}
                    <span class="mono data-path">{df.path}</span>
                  {/if}
                  {#each df.sections as sec}
                    <a class="badge badge-exe mono" href={sectionHref(df, sec)} title="Keys of [{sec.name}]">[{sec.name}]</a>
                  {/each}
                </div>
                <div class="prose data-text">{@html atlasInline(df.text)}</div>
              </li>
            {/each}
          </ul>
        </section>
      {/if}
    </div>
  </div>

  {#if subject.trails.length > 0 || subject.trees.length > 0 || subject.guides.length > 0}
    <section class="card related">
      <div class="card-header"><h2>Trails, class hierarchies and guides</h2></div>
      <div class="card-body related-grid">
        {#each subject.trails as t}
          <a class="related-item" href={trailHref(t.slug)}>
            <Icon name="trail" size={20} />
            <span><span class="related-kind">Trail</span><span class="related-title">{t.title}</span><span class="related-summary">{t.summary}</span></span>
          </a>
        {/each}
        {#each subject.trees as t}
          <a class="related-item" href={treeHref(t.slug)}>
            <Icon name="tree" size={20} />
            <span><span class="related-kind">Class hierarchy</span><span class="related-title">{t.title}</span><span class="related-summary">{t.summary}</span></span>
          </a>
        {/each}
        {#each subject.guides as g}
          <a class="related-item" href={guideHref(g.slug)}>
            <Icon name="guide" size={20} />
            <span><span class="related-kind">Guide</span><span class="related-title">{g.title}</span></span>
          </a>
        {/each}
      </div>
    </section>
  {/if}

  <p class="source faint mono">Written in {subject.sourcePath}</p>
{/if}

<style>
  .crumb-icon {
    display: inline-flex;
    align-items: center;
    gap: 0.4rem;
  }
  span.crumb-icon {
    color: var(--text);
  }
  .head {
    margin-bottom: 1.5rem;
  }
  .head-body {
    display: flex;
    gap: 1.5rem;
    align-items: flex-start;
  }
  .head-icon {
    display: inline-flex;
    padding: 10px;
    color: var(--accent);
    border: 1px solid var(--border-strong);
    background: var(--bg-muted);
    --icon-stroke: 1.75px;
  }
  .head-text {
    min-width: 0;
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
    margin: 0.4rem 0 0;
  }
  @media (max-width: 640px) {
    .head-icon {
      display: none;
    }
  }
  .subject-grid {
    display: grid;
    grid-template-columns: minmax(0, 1.25fr) minmax(0, 1fr);
    gap: 1.5rem;
    align-items: start;
  }
  @media (max-width: 1100px) {
    .subject-grid {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .side-col {
    display: flex;
    flex-direction: column;
    gap: 1.5rem;
  }
  .start-list {
    list-style: none;
    margin: 0;
    padding: 0.4rem 0;
  }
  .start-list li {
    display: grid;
    grid-template-columns: 1.6rem 24px minmax(0, 1fr);
    gap: 0.6rem;
    align-items: start;
    padding: 0.75rem 1.5rem;
    border-bottom: 1px solid var(--border-soft);
  }
  .start-list li:last-child {
    border-bottom: none;
  }
  .start-num {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-h3);
    color: var(--amber);
    line-height: 1.2;
  }
  .start-icon {
    color: var(--accent);
    padding-top: 2px;
  }
  .start-name {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem;
  }
  .start-name > a.mono {
    font-weight: 600;
    font-size: var(--fs-sm);
    overflow-wrap: anywhere;
  }
  .start-note {
    margin-top: 0.2rem;
    color: var(--text);
    font-size: var(--fs-body);
  }
  .place-list,
  .data-list {
    list-style: none;
    margin: 0;
    padding: 0.4rem 0;
  }
  .place-list li,
  .data-list li {
    padding: 0.65rem 1.5rem;
    border-bottom: 1px solid var(--border-soft);
    font-size: var(--fs-body);
  }
  .place-list li:last-child,
  .data-list li:last-child {
    border-bottom: none;
  }
  .place-list .chip {
    margin-right: 0.5rem;
    vertical-align: middle;
  }
  .data-head {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.4rem;
    color: var(--accent);
  }
  span.data-path {
    color: var(--text-heading);
  }
  .data-path {
    font-size: var(--fs-sm);
    font-weight: 600;
  }
  .data-text {
    margin-top: 0.25rem;
    color: var(--text-lead);
  }
  .prose :global(code) {
    padding: 0.06em 0.3em;
    background: var(--code-literal-bg);
    color: var(--code-literal);
    font-size: 0.86em;
  }
  .prose :global(a:has(> code)) {
    color: var(--code-link);
    text-decoration: underline;
    text-decoration-thickness: 1px;
    text-underline-offset: 0.22em;
    text-decoration-color: color-mix(in srgb, currentColor 45%, transparent);
  }
  .prose :global(a code) {
    padding: 0;
    background: none;
    color: inherit;
  }
  .related {
    margin-top: 1.5rem;
  }
  .related-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, 380px), 1fr));
    gap: 0.75rem;
  }
  .related-item {
    display: flex;
    gap: 0.7rem;
    align-items: flex-start;
    padding: 0.75rem 0.9rem;
    border: 1px solid var(--border-soft);
    background: var(--bg-muted);
    color: var(--accent);
  }
  .related-item:hover {
    border-color: var(--accent);
    text-decoration: none;
  }
  .related-item > span {
    display: flex;
    flex-direction: column;
    gap: 0.15rem;
  }
  .related-kind {
    font-size: var(--fs-label);
    font-weight: 600;
    color: var(--text-muted);
  }
  .related-title {
    font-weight: 600;
    color: var(--text-heading);
  }
  .related-summary {
    font-size: var(--fs-sm);
    color: var(--text-lead);
  }
  .source {
    margin: 1.5rem 0 0;
    font-size: var(--fs-xs);
  }
</style>
