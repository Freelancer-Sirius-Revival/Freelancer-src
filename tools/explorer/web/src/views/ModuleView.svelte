<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import PagedList from '../components/PagedList.svelte';
  import Icon from '../components/Icon.svelte';
  import { atlasInline, atlasMarkdown, refHref, refIcon } from '../lib/atlas';
  import { loadAtlasModuleIntro, loadModuleDetail } from '../lib/data';
  import { fileHref, moduleHref, routeToHash, subjectHref, subsystemHref, symbolHref } from '../lib/router';
  import type { AtlasModuleIntro, ModuleDetail } from '../lib/types';

  let { moduleName }: { moduleName: string } = $props();

  let detail = $state<ModuleDetail | null>(null);
  let error = $state<string | null>(null);
  let symFilter = $state('');
  let symKindFilter = $state('all');
  let intro = $state<AtlasModuleIntro | null>(null);

  $effect(() => {
    symFilter = '';
    symKindFilter = 'all';
    detail = null;
    error = null;
    intro = null;
    const name = moduleName;
    loadModuleDetail(name)
      .then((d) => { if (name === moduleName) detail = d; })
      .catch((e) => { if (name === moduleName) error = e instanceof Error ? e.message : String(e); });
    loadAtlasModuleIntro(name).then((d) => {
      if (name === moduleName) intro = d;
    });
  });

  let filteredSymbols = $derived.by(() => {
    if (!detail) return [];
    const q = symFilter.trim().toLowerCase();
    return detail.symbols
      .filter((s) => symKindFilter === 'all' || s.kind === symKindFilter)
      .filter((s) => !q || s.name.toLowerCase().includes(q) ||
        s.file.toLowerCase().includes(q) || s.retailAddress?.toLowerCase().includes(q));
  });

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>{moduleName}</span>
</PageHeader>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !detail}
  <p class="muted">Loading module {moduleName}…</p>
{:else}
  <section class="card hud" style="margin-bottom: 1.5rem;">
    <div class="card-body">
      <div class="mod-head">
        <div>
          <span class="eyebrow amber">Module</span>
          <h1 bind:this={pageTitle} tabindex="-1" class="mod-title">{detail.name}</h1>
          <p class="mod-summary">{detail.summary}</p>
        </div>
        <div class="badges">
          <span class="badge badge-{detail.kind}">{detail.kind.toUpperCase()}</span>
          {#if detail.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
          {#if detail.isResource}<span class="badge badge-res">resource-only</span>{/if}
          {#if detail.retail}
            <span class="badge badge-neutral mono">
              {detail.retail.retailBinary} ({detail.retail.imageBaseHex}..{detail.retail.endHex})
            </span>
          {/if}
        </div>
      </div>
      <div class="meta-line faint mono">
        Project: {detail.projectFile} · {detail.fileCount} files · {detail.lineCount.toLocaleString()} lines · <span title="Translation units">{detail.tuCount} TUs</span> · {detail.symbolCount.toLocaleString()} symbols
      </div>
    </div>
  </section>

  {#if intro}
    <section class="card start-card">
      <div class="card-header">
        <h2>Overview</h2>
        {#if intro.subjects.length > 0}
          <div class="start-subjects">
            {#each intro.subjects as sub}
              <a class="chip subject-chip" href={subjectHref(sub.slug)}><Icon name={sub.icon} size={14} />&nbsp;{sub.title}</a>
            {/each}
          </div>
        {/if}
      </div>
      <div class="card-body start-body">
        <div class="start-intro prose">{@html atlasMarkdown(intro.intro)}</div>
        {#if intro.entries.length > 0}
          <div class="entry-col">
            <span class="eyebrow">Entry points</span>
            <ul class="entry-list">
              {#each intro.entries as ref}
                <li>
                  <span class="entry-icon"><Icon name={refIcon(ref)} size={18} /></span>
                  <div>
                    <a class="mono entry-name" href={refHref(ref)}>{ref.name}</a>
                    <div class="entry-note prose">{@html atlasInline(ref.note)}</div>
                  </div>
                </li>
              {/each}
            </ul>
          </div>
        {/if}
      </div>
    </section>
  {/if}

  <div class="two-col">
    <section class="card">
      <div class="card-header">
        <h2>Folders ({detail.subsystems.length})</h2>
      </div>
      <div style="overflow-x: auto; max-height: 460px; overflow-y: auto;">
        {#if detail.subsystems.length === 0}
          <p class="muted" style="padding: 1rem 1.5rem;">No C/C++ source folders in this module.</p>
        {:else}
          <table class="data-table">
            <thead>
              <tr>
                <th>Folder</th>
                <th>Files</th>
                <th>Lines</th>
              </tr>
            </thead>
            <tbody>
              {#each detail.subsystems as sub}
                <tr>
                  <td class="mono" style="padding-left: {1.5 + (sub.path ? sub.path.split('/').length * 0.85 : 0)}rem">
                    <a href={subsystemHref(detail.name, sub.path)}>
                      {sub.path || '(module root)'}
                    </a>
                  </td>
                  <td>{sub.fileCount}</td>
                  <td>{sub.lineCount.toLocaleString()}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        {/if}
      </div>
    </section>

    <section class="card">
      <div class="card-header">
        <h2>Most Referenced Classes & Types</h2>
        {#if detail.topClasses.length}<a href={routeToHash({ view: 'types', module: detail.name })}>All types</a>{/if}
      </div>
      <div style="overflow-x: auto; max-height: 460px; overflow-y: auto;">
        {#if detail.topClasses.length === 0}
          <p class="muted" style="padding: 1rem 1.5rem;">No indexed classes in this module.</p>
        {:else}
          <table class="data-table">
            <thead>
              <tr>
                <th>Type</th>
                <th>Kind</th>
                <th>Refs</th>
                <th>Derived</th>
                <th>Methods</th>
              </tr>
            </thead>
            <tbody>
              {#each detail.topClasses as cls}
                <tr>
                  <td class="mono"><a href={symbolHref(cls.symbolId)}>{cls.name}</a></td>
                  <td><span class="badge badge-neutral">{cls.kind}</span></td>
                  <td>{cls.refCount.toLocaleString()}</td>
                  <td>{cls.derivedCount ?? 0}</td>
                  <td>{cls.methodCount ?? 0}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        {/if}
      </div>
    </section>
  </div>

  <div class="two-col" style="margin-top: 1.5rem;">
    <section class="card">
      <div class="card-header">
        <h2>Outgoing Dependencies ({detail.outgoingDeps.length})</h2>
      </div>
      <div class="card-body">
        {#if detail.outgoingDeps.length === 0}
          <p class="muted">No outgoing dependencies.</p>
        {:else}
          {#each detail.outgoingDeps as dep}
            <details class="dep-card">
              <summary>
                <a href={moduleHref(dep.target ?? '')} class="mono"><strong>{dep.target}</strong></a>
                <span class="dep-badges">
                  {#each dep.kinds as k}
                    <span class="badge badge-neutral">{k}</span>
                  {/each}
                  {#if dep.symbolRefCount > 0}
                    <span class="faint">{dep.symbolRefCount.toLocaleString()} symbol refs</span>
                  {/if}
                </span>
              </summary>
              {#if dep.topSymbols.length > 0}
                <div class="dep-syms">
                  {#each dep.topSymbols as s}
                    <a class="badge badge-neutral mono" href={symbolHref(s.symbolId)}>
                      {s.name} ({s.count})
                    </a>
                  {/each}
                </div>
              {:else}
                <p class="faint" style="margin: 0.4rem 0 0; font-size: var(--fs-sm);">No direct cross-module symbol references recorded (build/runtime dependency).</p>
              {/if}
            </details>
          {/each}
        {/if}
      </div>
    </section>

    <section class="card">
      <div class="card-header">
        <h2>Incoming Dependents ({detail.incomingDeps.length})</h2>
      </div>
      <div class="card-body">
        {#if detail.incomingDeps.length === 0}
          <p class="muted">No other modules depend on {detail.name}.</p>
        {:else}
          {#each detail.incomingDeps as dep}
            <details class="dep-card">
              <summary>
                <a href={moduleHref(dep.source ?? '')} class="mono"><strong>{dep.source}</strong></a>
                <span class="dep-badges">
                  {#each dep.kinds as k}
                    <span class="badge badge-neutral">{k}</span>
                  {/each}
                  {#if dep.symbolRefCount > 0}
                    <span class="faint">{dep.symbolRefCount.toLocaleString()} symbol refs</span>
                  {/if}
                </span>
              </summary>
              {#if dep.topSymbols.length > 0}
                <div class="dep-syms">
                  {#each dep.topSymbols as s}
                    <a class="badge badge-neutral mono" href={symbolHref(s.symbolId)}>
                      {s.name} ({s.count})
                    </a>
                  {/each}
                </div>
              {:else}
                <p class="faint" style="margin: 0.4rem 0 0; font-size: var(--fs-sm);">Build or runtime dependency.</p>
              {/if}
            </details>
          {/each}
        {/if}
      </div>
    </section>
  </div>

  <section class="card" style="margin-top: 1.5rem;">
    <div class="card-header">
      <h2>Top-level symbols ({filteredSymbols.length.toLocaleString()})</h2>
      <div style="display: flex; gap: 0.5rem; flex-wrap: wrap;">
        <select class="input" bind:value={symKindFilter} aria-label="Filter symbol kind">
          <option value="all">All kinds</option>
          {#each [...new Set(detail.symbols.map(s => s.kind))].sort() as kind}
            <option value={kind}>{kind}</option>
          {/each}
        </select>
        <input class="input" type="search" aria-label="Filter symbols" placeholder="Name, file or address" bind:value={symFilter} />
      </div>
    </div>
    <PagedList items={filteredSymbols} label="symbols" filter={symKindFilter + '/' + symFilter}>
      {#snippet children(rows)}
        <div style="overflow-x: auto;">
          <table class="data-table">
            <thead>
              <tr>
                <th>Symbol</th>
                <th>Kind</th>
                <th>Declared in</th>
                <th>Retail</th>
                <th>Refs</th>
              </tr>
            </thead>
            <tbody>
              {#each rows as s}
                <tr>
                  <td class="mono"><a href={symbolHref(s.symbolId)}>{s.name}</a></td>
                  <td><span class="badge badge-neutral">{s.kind}</span></td>
                  <td class="mono"><a href={fileHref(s.file, s.line)}>{s.file}:{s.line}</a></td>
                  <td class="mono faint">{s.retailAddress ?? '—'}</td>
                  <td>{s.refCount}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {/snippet}
    </PagedList>
  </section>
{/if}

<style>
  .start-card {
    margin-bottom: 1.5rem;
  }
  .start-subjects {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
  }
  .subject-chip {
    font-family: var(--font-body);
    font-size: var(--fs-sm);
  }
  .start-body {
    display: grid;
    grid-template-columns: minmax(0, 1.1fr) minmax(0, 1fr);
    gap: 1.25rem 2.5rem;
  }
  @media (max-width: 1100px) {
    .start-body {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .start-intro {
    max-width: 44em;
    font-size: var(--fs-prose);
    line-height: var(--lh-prose);
  }
  .start-intro :global(p) {
    margin: 0 0 0.75rem;
  }
  .entry-list {
    list-style: none;
    margin: 0.5rem 0 0;
    padding: 0;
  }
  .entry-list li {
    display: grid;
    grid-template-columns: 22px minmax(0, 1fr);
    gap: 0.55rem;
    padding: 0.5rem 0;
    border-bottom: 1px solid var(--border-soft);
  }
  .entry-list li:last-child {
    border-bottom: none;
  }
  .entry-icon {
    color: var(--accent);
    padding-top: 2px;
  }
  .entry-name {
    font-weight: 600;
    font-size: var(--fs-sm);
    overflow-wrap: anywhere;
  }
  .entry-note {
    font-size: var(--fs-body);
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
  .mod-head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 1rem;
    flex-wrap: wrap;
  }
  .mod-title {
    margin: 0.35rem 0 0.4rem;
    font-size: var(--fs-title);
    line-height: var(--lh-tight);
  }
  .mod-summary {
    margin: 0;
    max-width: 760px;
    color: var(--text-lead);
    font-size: var(--fs-lead);
  }
  .badges {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
  }
  .meta-line {
    margin-top: 0.9rem;
    padding-top: 0.75rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-sm);
  }
  .two-col {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 1.5rem;
  }
  @media (max-width: 960px) {
    .two-col {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .dep-card {
    border: 1px solid var(--border-soft);
    background: var(--bg-muted);
    padding: 0.55rem 0.8rem;
    margin-bottom: 0.5rem;
  }
  .dep-card[open] {
    border-color: var(--border-strong);
  }
  .dep-card summary {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 0.5rem;
    flex-wrap: wrap;
    min-height: 28px;
  }
  .dep-badges {
    display: inline-flex;
    flex-wrap: wrap;
    gap: 0.3rem;
    align-items: center;
    font-size: var(--fs-sm);
  }
  .dep-syms {
    display: flex;
    flex-wrap: wrap;
    gap: 0.35rem;
    margin-top: 0.6rem;
    padding-top: 0.55rem;
    border-top: 1px solid var(--border-soft);
  }
</style>
