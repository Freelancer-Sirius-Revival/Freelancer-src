<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import PagedList from '../components/PagedList.svelte';
  import Icon from '../components/Icon.svelte';
  import { searchItemIcon } from '../lib/atlas';
  import { loadAtlasSymbolIcons, loadIniBrowserIndex, loadIniIndex } from '../lib/data';
  import { fileHref, iniSearchHref, moduleHref, navigate, routeToHash, symbolHref } from '../lib/router';
  import { isRetailAddressQuery, matchParts, searchEngine, searchItemHref } from '../lib/search';
  import type { AtlasSymbolIcons, IniIndex, IniKeyItem, RetailIndex, RetailMatchResult, SearchItem } from '../lib/types';

  let {
    initialQuery,
    initialTab,
    initialIniId,
  }: {
    initialQuery: string;
    initialTab?: string;
    initialIniId?: string;
  } = $props();

  let query = $state('');
  let tab = $state<string>('all');
  let selectedIniId = $state<string | null>(null);
  let textResults = $state.raw<SearchItem[]>([]);
  let symbolIcons = $state<AtlasSymbolIcons>({});
  loadAtlasSymbolIcons().then((m) => { symbolIcons = m; });
  let retailResults = $state<RetailMatchResult[]>([]);
  let iniIndex = $state<IniIndex | null>(null);
  let iniBrowser = $state(false);
  let retailIndex = $state<RetailIndex | null>(null);
  let membersReady = $state(false);
  let coreReady = $state(false);
  let loading = $state(true);
  let docsUnavailable = $state(false);

  $effect(() => {
    query = initialQuery;
    tab = initialTab || 'all';
    selectedIniId = initialIniId || null;
  });

  async function initIndices() {
    if (!coreReady) {
      loading = true;
      await Promise.all([
        searchEngine.ensureCore(),
        searchEngine.ensureDocuments().catch(() => { docsUnavailable = true; }),
      ]);
      coreReady = true;
      loading = false;
    }
    runSearch();
    // Load member shard lazily
    if (!membersReady) {
      searchEngine.ensureMembers().then(() => {
        membersReady = true;
        runSearch();
      });
    }
  }

  $effect(() => {
    void initialQuery;
    void initialTab;
    initIndices();
  });

  // The retail index is loaded for an address query or the retail tab, the INI index for the
  // INI tab or a selected INI item.
  $effect(() => {
    if (retailIndex) return;
    if (tab === 'retail' || isRetailAddressQuery(query.trim())) {
      searchEngine.ensureRetail().then((idx) => {
        retailIndex = idx;
        runSearch();
      });
    }
  });

  $effect(() => {
    if (iniIndex) return;
    if (tab === 'ini' || selectedIniId) {
      loadIniIndex().then((idx) => {
        iniIndex = idx;
      });
      // The data of a release without the INI browser has no such index.
      loadIniBrowserIndex().then(() => { iniBrowser = true; }).catch(() => {});
    }
  });

  function runSearch() {
    const q = query.trim();
    if (!q) {
      textResults = [];
      retailResults = [];
      return;
    }
    retailResults = tab !== 'docs' && isRetailAddressQuery(q) && retailIndex ? searchEngine.searchRetail(q) : [];
    textResults = tab === 'retail' || tab === 'ini' ? [] : searchEngine.searchText(q, Infinity, tab);
  }

  let selectedIniItem = $derived<IniKeyItem | null>(
    iniIndex && selectedIniId
      ? (iniIndex.items.find((i) => i.id === selectedIniId) ?? null)
      : null
  );

  let iniBrowseItems = $derived.by(() => {
    if (!iniIndex) return [];
    const q = query.trim().toLowerCase();
    const qSection = q.replace(/^\[|\]$/g, '');
    return iniIndex.items.filter(
      (i) =>
        !q ||
        i.name.toLowerCase().includes(q) ||
        (qSection.length > 0 && i.sections.some((s) => s.toLowerCase().includes(qSection)))
    );
  });

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span class="search-title" title={query}>Search{#if query.trim()} &ldquo;{query.trim()}&rdquo;{/if}</span>
</PageHeader>

<section class="card hud" style="margin-bottom: 1.5rem;">
  <div class="card-body">
    <h1 bind:this={pageTitle} tabindex="-1" class="page-title">Search code and documentation</h1>
    <div class="search-row">
      <input
        class="input search-big"
        type="search"
        value={query}
        oninput={(event) => {
          query = event.currentTarget.value;
          selectedIniId = null;
          history.replaceState(history.state, '', routeToHash({ view: 'search', query, tab }));
          runSearch();
        }}
        placeholder="e.g. CShip::SetTarget, distance_render, 0x06295c40, Common+0x35c40, Ship.cpp..."
        aria-label="Search query"
      />
      <div class="tabs">
        {#each [['all', 'All'], ['docs', 'Docs and guides'], ['symbols', 'Symbols'], ['files', 'Files and modules'], ['ini', 'INI keys'], ['retail', 'Retail addresses']] as [id, lbl]}
          <button
            class="btn"
            class:active={tab === id}
            aria-pressed={tab === id}
            onclick={() => navigate({ view: 'search', query, tab: id })}
          >
            {lbl}
          </button>
        {/each}
      </div>
    </div>
    <p class="faint" style="margin: 0.75rem 0 0; font-size: var(--fs-sm);">
      {#if docsUnavailable && (tab === 'docs' || tab === 'all')}
        Documentation search is unavailable. Rebuild the Explorer data and reload this page.
      {:else if tab === 'docs'}
        Search page titles, headings, examples and text. Select a match to open its section.
      {:else}
        Text in quotes finds only names, paths and documentation with exactly this text. Retail lookup accepts an absolute virtual address (<code class="mono">0x06295c40</code>) or <code class="mono">module+offset</code> (<code class="mono">Common+35c40</code>, <code class="mono">rp8+0x1234</code>).
      {/if}
      {#if !membersReady} Loading method & field index…{/if}
    </p>
  </div>
</section>

{#if retailResults.length > 0 || tab === 'retail'}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-header">
      <h2>Retail Address Lookup</h2>
      {#if retailIndex}
        <span class="faint" style="font-size: var(--fs-sm);">
          {retailIndex.totalFunctionsTagged.toLocaleString()} functions currently carry <code>// Retail: 0x...</code> tags
        </span>
      {/if}
    </div>
    <div class="card-body">
      <div class="notice-banner" style="margin-bottom: 0.75rem;">
        Matches are resolved by the <strong>nearest function start at or below the query address</strong> within the same module. Only definitions annotated with <code>// Retail: 0x...</code> are indexed.
      </div>
      {#if retailResults.length > 0}
        <table class="data-table">
          <thead>
            <tr><th>Module</th><th>Query VA</th><th>Offset</th><th>Nearest function start</th><th>Delta</th><th>Source</th></tr>
          </thead>
          <tbody>
            {#each retailResults as r}
              <tr>
                <td class="mono"><a href={moduleHref(r.module)}>{r.module}</a> <span class="faint">({r.retailBinary})</span></td>
                <td class="mono">{r.queryAddress}</td>
                <td class="mono">+{r.offset}</td>
                {#if r.match}
                  <td class="mono">
                    <a href={symbolHref(r.match.symbolId)}><strong>{r.match.name}</strong></a>
                    <span class="faint">({r.match.hex})</span>
                  </td>
                  <td class="mono">+0x{(r.delta ?? 0).toString(16)}</td>
                  <td class="mono"><a href={fileHref(r.match.file, r.match.line)}>{r.match.file}:{r.match.line}</a></td>
                {:else}
                  <td colspan="3" class="muted">No function tagged with <code>// Retail:</code> at or below {r.queryAddress} in {r.module}.</td>
                {/if}
              </tr>
            {/each}
          </tbody>
        </table>
      {:else if tab === 'retail' && retailIndex}
        <p class="muted" style="margin-top: 0;">Enter an address above (for example <code class="mono">0x06295c40</code> or <code class="mono">Common+0x35c40</code>), or inspect retail module base ranges below:</p>
        <div style="overflow-x: auto;">
          <table class="data-table">
            <thead>
              <tr><th>Module</th><th>Retail binary</th><th>ImageBase</th><th>End</th><th>Tagged functions</th></tr>
            </thead>
            <tbody>
              {#each Object.entries(retailIndex.bases) as [mod, info]}
                <tr>
                  <td class="mono"><a href={moduleHref(mod)}>{mod}</a></td>
                  <td class="mono">{info.retailBinary}</td>
                  <td class="mono">{info.imageBaseHex}</td>
                  <td class="mono">{info.endHex}{#if info.endEstimated} <span class="faint">(est.)</span>{/if}</td>
                  <td>{(retailIndex.byModule[mod] || []).length}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {/if}
    </div>
  </section>
{/if}

{#if tab === 'ini' && iniBrowser}
  <p class="ini-link">
    <a class="btn" href={query.trim() ? iniSearchHref(query.trim()) : '#/ini'}>
      <Icon name="data" /> {#if query.trim()}Type, default and effect of &ldquo;{query.trim()}&rdquo; in the INI files{:else}INI files with type, default and effect of every key{/if}
    </a>
  </p>
{/if}

{#if selectedIniItem}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-header">
      <h2 class="mono">INI {selectedIniItem.kind === 'section' ? 'Section' : 'Key'}: {selectedIniItem.name}</h2>
      <span class="badge badge-neutral">Extracted (not curated)</span>
    </div>
    <div class="card-body" style="overflow-x:auto">
      {#if iniIndex && tab !== 'ini'}
        <p class="faint" style="margin: 0 0 0.75rem; font-size: var(--fs-sm);">{iniIndex.disclaimer}</p>
      {/if}
      <table class="data-table">
        <thead>
          <tr><th>Section</th><th>Parser</th><th>Reader function</th><th>Target member (inferred)</th><th>Location</th></tr>
        </thead>
        <tbody>
          {#each selectedIniItem.occurrences as occ}
            <tr>
              <td class="mono">
                {#if occ.section}
                  [{occ.section}]{#if occ.sectionInferred} <span class="faint">(inferred)</span>{/if}
                {:else}
                  —
                {/if}
              </td>
              <td><span class="badge badge-neutral">{occ.parser}</span></td>
              <td class="mono">
                {#if occ.functionId && occ.functionName}
                  <a href={symbolHref(occ.functionId)}>{occ.functionName}</a>
                {:else}
                  <span class="faint">—</span>
                {/if}
              </td>
              <td class="mono">{occ.targetMember ?? '—'}</td>
              <td class="mono"><a href={fileHref(occ.file, occ.line)}>{occ.file}:{occ.line}</a></td>
            </tr>
          {/each}
        </tbody>
      </table>
    </div>
  </section>
{/if}

{#if tab === 'ini'}
  <section class="card">
    <div class="card-header">
      <h2>Extracted INI Sections & Keys {#if iniIndex}({iniIndex.uniqueSections} sections, {iniIndex.uniqueKeys} keys){/if}</h2>
      <span class="badge badge-neutral">Extracted (not curated)</span>
    </div>
    {#if !iniIndex}
      <p class="muted" style="padding: 1rem 1.5rem;">Loading INI index…</p>
    {:else}
      <p class="faint" style="padding: 0.75rem 1.5rem 0; margin: 0; font-size: var(--fs-sm);">{iniIndex.disclaimer}</p>
      <PagedList items={iniBrowseItems} filter={query} label="INI entries">
        {#snippet children(rows)}
          <div style="overflow-x: auto; margin-top: 0.5rem;">
            <table class="data-table">
              <thead>
                <tr><th>Kind</th><th>Name</th><th>Sections</th><th>Reader(s)</th><th>Target member</th></tr>
              </thead>
              <tbody>
                {#each rows as item}
                  <tr>
                    <td><span class="badge badge-neutral">{item.kind}</span></td>
                    <td class="mono">
                      <a href={routeToHash({view: 'search', query, tab, ini: item.id})}><strong>{item.name}</strong></a>
                    </td>
                    <td class="mono muted">{item.sections.slice(0, 3).map((s) => `[${s}]`).join(', ') || '—'}</td>
                    <td class="mono">
                      {#if item.occurrences[0]?.functionId}
                        <a href={symbolHref(item.occurrences[0].functionId)}>{item.occurrences[0].functionName}</a>
                        {#if item.occurrences.length > 1}
                          <span class="faint"> (+{item.occurrences.length - 1})</span>
                        {/if}
                      {:else if item.occurrences[0]}
                        <a href={fileHref(item.occurrences[0].file, item.occurrences[0].line)}>{item.occurrences[0].file}:{item.occurrences[0].line}</a>
                      {:else}
                        <span class="faint">—</span>
                      {/if}
                    </td>
                    <td class="mono faint">{item.occurrences.find((o) => o.targetMember)?.targetMember ?? '—'}</td>
                  </tr>
                {/each}
              </tbody>
            </table>
          </div>
        {/snippet}
      </PagedList>
    {/if}
  </section>
{:else if tab !== 'retail'}
  <section class="card">
    <div class="card-header">
      <h2>Results ({textResults.length})</h2>
    </div>
    {#if loading}
      <p class="muted" style="padding: 1rem 1.5rem;">Loading search index…</p>
    {:else if !query.trim()}
      <p class="muted" style="padding: 1rem 1.5rem;">
        Try a phrase from the docs, a symbol, a file path, an INI key or a retail address.
      </p>
    {:else if textResults.length === 0}
      <p class="muted" style="padding: 1rem 1.5rem;">No matches for "{query}".</p>
    {:else}
      <PagedList items={textResults} filter={tab + '/' + query} label="results">
        {#snippet children(rows)}
          <div style="overflow-x: auto;">
            <table class="data-table">
              <thead>
                <tr><th>Kind</th><th>Name</th>{#if tab !== 'docs'}<th>Module</th>{/if}<th>Location / Context</th></tr>
              </thead>
              <tbody>
                {#each rows as item}
                  {@const article = item.kind === 'doc' || item.kind === 'guide'}
                  <tr>
                    <td><span class="badge badge-neutral kind-badge"><Icon name={searchItemIcon(item, symbolIcons)} size={14} />{item.kind}</span></td>
                    <td class:mono={!article} colspan={article && tab !== 'docs' ? 2 : 1}>
                      <a href={searchItemHref(item)}>{#each matchParts(item.name, query) as part}{#if part.hit}<mark>{part.text}</mark>{:else}{part.text}{/if}{/each}</a>
                      {#if item.retail}<span class="badge badge-exe mono" style="margin-left: 0.4rem;">{item.retail}</span>{/if}
                    </td>
                    {#if article}
                      <td class="muted path-cell">{#each matchParts(item.sub, query) as part}{#if part.hit}<mark>{part.text}</mark>{:else}{part.text}{/if}{/each}</td>
                    {:else}
                      <td class="mono"><a href={moduleHref(item.module)}>{item.module}</a></td>
                      <td class="mono muted path-cell">{item.sub}</td>
                    {/if}
                  </tr>
                {/each}
              </tbody>
            </table>
          </div>
        {/snippet}
      </PagedList>
    {/if}
  </section>
{/if}

<style>
  .search-title {
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
  }
  .kind-badge {
    gap: 0.35rem;
  }
  .ini-link {
    margin: 0 0 1.5rem;
  }
  .ini-link .btn {
    padding: 0.4rem 0.85rem;
    overflow-wrap: anywhere;
  }
  /* The part of a name that matches the query. */
  .data-table mark {
    background: var(--amber-soft);
    color: inherit;
  }
  .page-title {
    margin: 0.35rem 0 1rem;
    font-size: var(--fs-title);
  }
  .search-row {
    display: flex;
    flex-direction: column;
    gap: 0.75rem;
  }
  .search-big {
    width: 100%;
    min-height: 46px;
    font-size: var(--fs-body);
    padding: 0 14px;
  }
  .tabs {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
  }
  /* File paths wrap at any character instead of running out of the table. */
  .path-cell {
    min-width: 16em;
    overflow-wrap: anywhere;
  }
</style>
