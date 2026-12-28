<script lang="ts">
  import { tick } from 'svelte';
  import PageHeader from '../components/PageHeader.svelte';
  import PagedList from '../components/PagedList.svelte';
  import { loadIniBrowserIndex, loadIniFile } from '../lib/data';
  import { findSection, iniText, searchIni } from '../lib/ini';
  import { docHref, fileHref, iniHref, iniSearchHref, navigate, routeToHash, type Route } from '../lib/router';
  import { isRestoring } from '../lib/scroll-memory';
  import type { IniBrowserIndex, IniFile, IniGroup, IniRow } from '../lib/types';

  let { route }: { route: Extract<Route, { view: 'ini' }> } = $props();

  let index = $state.raw<IniBrowserIndex>();
  let loaded = $state.raw<IniFile>();
  let file = $derived(loaded?.id === route.file ? loaded : undefined);
  let error = $state('');
  let search = $derived(route.query ?? '');
  let pageTitle = $state<HTMLHeadingElement>();
  let sectionCard = $state<HTMLElement>();
  let sectionList = $state<HTMLElement>();

  const message = (e: unknown) => (e instanceof Error ? e.message : String(e));

  loadIniBrowserIndex()
    .then((d) => { index = d; })
    .catch((e) => { error = message(e); });

  $effect(() => {
    const id = route.file;
    if (!id || !entries.some((f) => f.id === id)) return;
    let cancelled = false;
    loadIniFile(id)
      .then((d) => { if (!cancelled) loaded = d; })
      .catch((e) => { if (!cancelled) error = message(e); });
    return () => { cancelled = true; };
  });

  let entries = $derived(index?.topics.flatMap((t) => t.files) ?? []);
  let topic = $derived(index?.topics.find((t) => t.files.some((f) => f.id === route.file))?.title);
  let entry = $derived(entries.find((f) => f.id === route.file));
  let matches = $derived(index && search.trim() && !route.file ? searchIni(index, search) : undefined);

  const hasKey = (row: IniRow, key: string) =>
    [...row.keys, ...(row.also ?? [])].some((k) => k.toLowerCase() === key.toLowerCase());

  let section = $derived.by(() => {
    if (!file) return undefined;
    if (route.section) return findSection(file, route.section);
    const { key } = route;
    return (key && file.sections.find((s) => s.groups.some((g) => file!.groups[g].rows.some((r) => hasKey(r, key))))) ||
      file.sections[0];
  });
  let groups = $derived(section && file ? section.groups.map((g) => file!.groups[g]) : []);
  let selectedRow = $derived(route.key ? groups.flatMap((g) => g.rows).find((r) => hasKey(r, route.key!)) : undefined);

  // The search field stays in place while the page changes, so typing in it can go on.
  function setSearch(value: string) {
    search = value;
    if (/^#\/ini\/./.test(window.location.hash)) navigate({ view: 'ini', query: value });
    else history.replaceState(history.state, '', routeToHash({ view: 'ini', query: value }));
  }

  $effect(() => {
    const row = selectedRow;
    const shown = section;
    if (!shown) return;
    void tick().then(() => {
      // Only the list scrolls, the page keeps its place.
      const current = sectionList?.querySelector<HTMLElement>('[aria-current]');
      if (sectionList && current) {
        const top = current.offsetTop;
        if (top < sectionList.scrollTop || top + current.offsetHeight > sectionList.scrollTop + sectionList.clientHeight) {
          sectionList.scrollTop = top - sectionList.clientHeight / 2;
        }
      }
      if (isRestoring()) return;
      if (row) document.querySelector('tr.selected')?.scrollIntoView({ block: 'center' });
      else if (sectionCard && sectionCard.getBoundingClientRect().top < 100) sectionCard.scrollIntoView();
    });
  });

  const hasSectionTitle = (group: IniGroup) => group.title === `[${section?.name}]`;
  const keyCount = (list: IniGroup[]) => list.reduce((n, g) => n + g.rows.length, 0);
  const count = (n: number, one: string) => `${n.toLocaleString()} ${one}${n === 1 ? '' : 's'}`;
  const fileName = (id: string) => entries.find((f) => f.id === id)?.name.split(',')[0] ?? id;
</script>

{#snippet reference(group: IniGroup)}
  <a class="reference-link" href={docHref(group.document, group.anchor || undefined)} aria-label="Reference: {group.title}">Reference</a>
{/snippet}

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <a href="#/reference">Reference</a>
  <span class="sep">/</span>
  {#if route.file}
    <a href="#/ini">INI files</a>
    <span class="sep">/</span>
    <span aria-current="page">{entry?.name.split(',')[0] ?? route.file}{route.section && section ? ` [${section.name}]` : ''}</span>
  {:else}
    <span aria-current="page">INI files</span>
  {/if}
</PageHeader>

{#if /HTTP 404/.test(error)}
  <section class="card card-body hud missing">
    <h1 bind:this={pageTitle} tabindex="-1">INI files</h1>
    <p>This version of the Explorer data has no INI browser. The reference pages and the search have its INI keys.</p>
    <div class="actions">
      <a class="btn" href={docHref('docs/ini/README.md')}>INI reference</a>
      <a class="btn" href={routeToHash({ view: 'search', query: route.key ?? route.query ?? '', tab: 'ini' })}>Search INI keys</a>
    </div>
  </section>
{:else if error}
  <div class="notice-banner">{error}</div>
{:else}
  <section class="card card-body hud head">
    <div class="controls">
      <div class="head-text">
        {#if topic}<span class="eyebrow amber">{topic}</span>{/if}
        <h1 bind:this={pageTitle} tabindex="-1">{route.file ? (entry?.title ?? route.file) : 'INI files'}</h1>
      </div>
      <input class="input" type="search" value={search} oninput={(event) => setSearch(event.currentTarget.value)}
        placeholder="Find a key, section or file" aria-label="Find a key, section or file in all INI files" />
    </div>
    {#if route.file}
      {#if entry}
        <p class="path mono">{entry.path}{#if entry.decompOnly}<span class="badge badge-dll">Decomp only</span>{/if}</p>
        {#if file?.namedBy}
          {@const [id, name, key] = file.namedBy}
          <p class="muted">Named by <a class="mono" href={iniHref(id, name, key)}>{key}</a> in <a class="mono" href={iniHref(id, name)}>{fileName(id)} [{name}]</a></p>
        {/if}
      {/if}
    {:else}
      <p class="lead">
        Sections and keys of the data files, with type, default, effect and the source line that reads them.
        The texts come from the <a href={docHref('docs/ini/README.md')}>INI reference</a>.
      </p>
    {/if}
  </section>

  {#if !index}
    <p class="muted">Loading INI files…</p>
  {:else if route.file && !entry}
    <div class="notice-banner">There is no INI file <code>{route.file}</code>. <a href="#/ini">All INI files</a></div>
  {:else if route.file && !file}
    <p class="muted">Loading keys…</p>
  {:else if route.file && file}
    <div class="file-layout">
      <nav class="card section-nav" aria-label="Sections">
        <div class="card-header"><h2>Sections</h2></div>
        <ul bind:this={sectionList}>
          {#each file.sections as s}
            <li>
              <a class="mono" href={iniHref(file.id, s.name)} aria-current={s === section ? 'true' : undefined}>
                <span>[{s.name}]</span><span class="faint">{keyCount(s.groups.map((g) => file!.groups[g])) || ''}</span>
              </a>
            </li>
          {/each}
        </ul>
        <label>
          <span class="eyebrow">Section</span>
          <select class="input mono" value={section?.name}
            onchange={(e) => navigate({ view: 'ini', file: file!.id, section: e.currentTarget.value })}>
            {#each file.sections as s}<option value={s.name}>[{s.name}]</option>{/each}
          </select>
        </label>
      </nav>

      <section class="card keys" bind:this={sectionCard}>
        {#if !section}
          <p class="empty">This file has no section <code>[{route.section}]</code>.</p>
        {:else}
          <div class="card-header">
            <h2 class="mono">[{section.name}]</h2>
            <span class="marks">
              {#if section.decompOnly}<span class="badge badge-dll">Decomp only</span>{/if}
              <span class="muted">{count(keyCount(groups), 'key')}</span>
              {#if groups.length && hasSectionTitle(groups[0])}{@render reference(groups[0])}{/if}
            </span>
          </div>
          {#if section.label || section.aliases}
            <p class="note muted">
              {#if section.label}{section.label}{/if}
              {#if section.aliases}Other names: <span class="mono">{section.aliases.map((a) => `[${a}]`).join(', ')}</span>{/if}
            </p>
          {/if}
          {#if route.key && !selectedRow}
            <div class="notice-banner missing-key">
              <code>[{section.name}]</code> has no key <code>{route.key}</code>. <a href={iniSearchHref(route.key)}>Find it in all files</a>
            </div>
          {/if}
          {#if section.reference}
            <p class="empty">
              The keys of this section are free names.
              <a href={docHref(...section.reference)}>Reference</a>
            </p>
          {/if}
          {#each groups as group, i}
            {@const typed = group.rows.some((r) => r.type)}
            {@const withDefault = group.rows.some((r) => r.default)}
            {#if i || !hasSectionTitle(group)}
              <div class="group-head"><h3>{group.title}</h3>{@render reference(group)}</div>
            {/if}
            <table class="data-table key-table">
              <thead><tr>
                <th class="key">Key</th>
                {#if typed}<th class="type">Type</th>{/if}
                {#if withDefault}<th class="default">Default</th>{/if}
                <th>Effect</th>
                <th class="readers">Read by</th>
              </tr></thead>
              <tbody>
                {#each group.rows as row}
                  <tr class:selected={row === selectedRow} class:unused={row.noEffect}>
                    <td class="key">
                      {#if row.keys.length > 6}
                        <a class="mono" href={iniHref(file.id, section.name, row.keys[0])}>{row.keys[0]}</a>
                      {:else}
                        {#each row.keys as key}
                          <a class="mono" href={iniHref(file.id, section.name, key)}>{key}</a>
                        {:else}
                          <span>{@html iniText(row.label ?? '', group)}</span>
                        {/each}
                      {/if}
                      {#if row.label && row.keys.length}<small class="faint">{@html iniText(row.label, group)}</small>{/if}
                      {#if row.also}<small class="faint">also <span class="mono">{row.also.join(', ')}</span></small>{/if}
                      {#if row.noEffect}<span class="badge badge-private">No effect</span>{/if}
                      {#if row.decompOnly}<span class="badge badge-dll">Decomp only</span>{/if}
                    </td>
                    {#if typed}<td class="type" data-label="Type">{#if row.type}{@html iniText(row.type, group)}{/if}</td>{/if}
                    {#if withDefault}<td class="default" data-label="Default">{#if row.default}{@html iniText(row.default, group)}{/if}</td>{/if}
                    <td class="effect">
                      {#if row.meaning}<div>{@html iniText(row.meaning, group)}</div>{/if}
                      {#if row.values}<div><span class="muted">Parameters:</span> {@html iniText(row.values, group)}</div>{/if}
                      {#each row.more ?? [] as [title, text]}
                        <div><span class="muted">{title}:</span> {@html iniText(text, group)}</div>
                      {/each}
                      {#if row.links}
                        <div class="links"><span class="muted">See</span>
                          {#each row.links as [id, name]}
                            <a class="mono" href={iniHref(id, name || undefined)}>{[id === file.id && name ? '' : fileName(id), name && `[${name}]`].filter(Boolean).join(' ')}</a>
                          {/each}
                        </div>
                      {/if}
                    </td>
                    <td class="readers" data-label="Read by">
                      {#each row.readers ?? [] as [path, line, name]}
                        <a class="mono" href={fileHref(path, line)} title={name}>{path.slice(path.lastIndexOf('/') + 1)}<wbr />:{line}</a>
                      {/each}
                    </td>
                  </tr>
                {/each}
              </tbody>
            </table>
          {/each}
        {/if}
      </section>
    </div>
  {:else if matches}
    {@const { files, sections, keys } = matches}
    <p class="status muted" role="status">
      {count(keys.length, 'key')}, {count(sections.length, 'section')}, {count(files.length, 'file')}
      <a href={routeToHash({ view: 'search', query: search, tab: 'docs' })}>Search the texts of the reference</a>
    </p>
    {#if files.length || sections.length}
      <section class="card found">
        <div class="card-header"><h2>Files and sections</h2></div>
        <div class="card-body chips">
          {#each files as f}
            <a class="chip" href={iniHref(f.id)} title={f.title}>{f.name.split(',')[0]}</a>
          {/each}
          {#each sections.slice(0, 40) as s}
            <a class="chip" href={iniHref(s.file.id, s.name)}>{s.file.name.split(',')[0]}&nbsp;<strong>[{s.name}]</strong></a>
          {/each}
          {#if sections.length > 40}<span class="muted">and {count(sections.length - 40, 'more section')}</span>{/if}
        </div>
      </section>
    {/if}
    {#if keys.length}
      <section class="card">
        <div class="card-header"><h2>Keys</h2></div>
        <PagedList items={keys} filter={search} label="keys">
          {#snippet children(rows)}
            <table class="data-table hit-table">
              <thead><tr><th>Key</th><th>File</th><th>Sections</th></tr></thead>
              <tbody>
                {#each rows as hit}
                  <tr>
                    <td class="key"><a class="mono" href={iniHref(hit.file.id, hit.sections[0], hit.key)}>{hit.key}</a></td>
                    <td><a class="mono" href={iniHref(hit.file.id)}>{hit.file.name.split(',')[0]}</a> <span class="muted title">{hit.file.title}</span></td>
                    <td><div class="hit-sections">
                      {#each hit.sections.slice(0, 5) as name}
                        <a class="badge badge-exe mono" href={iniHref(hit.file.id, name, hit.key)}>[{name}]</a>
                      {/each}
                      {#if hit.sections.length > 5}<span class="muted">and {hit.sections.length - 5} more</span>{/if}
                    </div></td>
                  </tr>
                {/each}
              </tbody>
            </table>
          {/snippet}
        </PagedList>
      </section>
    {/if}
  {:else}
    <div class="topics">
      {#each index.topics as t}
        <section class="card">
          <div class="card-header"><h2>{t.title}</h2></div>
          <ul class="file-list">
            {#each t.files as f}
              <li>
                <a href={iniHref(f.id)}>
                  <span class="mono">{f.name}</span>
                  <span class="title">{f.title}{#if f.decompOnly}<span class="badge badge-dll">Decomp only</span>{/if}</span>
                </a>
              </li>
            {/each}
          </ul>
        </section>
      {/each}
    </div>
  {/if}
{/if}

<style>
  h1 { margin: 0; font-size: var(--fs-title); }
  .head { margin-bottom: 1.5rem; }
  .head p { margin: 0.6rem 0 0; }
  .head p.muted { margin-top: 0.3rem; font-size: var(--fs-sm); }
  .controls { display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 0.75rem; }
  .controls input { width: min(100%, 24rem); }
  .head-text { min-width: 0; }
  .head-text .eyebrow { display: block; margin-bottom: 0.3rem; }
  .lead { max-width: 46em; color: var(--text-lead); }
  .path .badge, .file-list .badge { margin-left: 0.5rem; }
  .path { color: var(--text-lead); font-size: var(--fs-sm); overflow-wrap: anywhere; }
  .missing p { color: var(--text-lead); }
  .actions { display: flex; flex-wrap: wrap; gap: 0.5rem; }
  .status { display: flex; flex-wrap: wrap; justify-content: space-between; gap: 0.5rem; margin: 0 0 1rem; }

  .topics { columns: 2; column-gap: 1.5rem; }
  .topics section { break-inside: avoid; margin-bottom: 1.5rem; }
  .file-list { list-style: none; margin: 0; padding: 0.4rem 0; }
  .file-list a {
    display: grid;
    grid-template-columns: minmax(0, 2fr) minmax(0, 3fr);
    gap: 0.2rem 1rem;
    padding: 0.45rem 1.5rem;
    color: var(--text);
  }
  .file-list a:hover { background: var(--bg-hover); text-decoration: none; }
  .file-list .mono { color: var(--accent-text); font-size: var(--fs-sm); overflow-wrap: anywhere; }
  .file-list .title { color: var(--text-lead); font-size: var(--fs-sm); }

  .found { margin-bottom: 1.5rem; }
  .chips { display: flex; flex-wrap: wrap; align-items: center; gap: 0.5rem; }
  .chip { overflow-wrap: anywhere; }
  .hit-sections { display: flex; flex-wrap: wrap; gap: 0.35rem; }

  .file-layout { display: grid; grid-template-columns: 250px minmax(0, 1fr); gap: 1.5rem; align-items: start; }
  .section-nav {
    position: sticky;
    top: calc(var(--nav-height) + var(--title-height, 0px) + 10px);
    display: flex;
    flex-direction: column;
    max-height: calc(100vh - var(--nav-height) - var(--title-height, 0px) - 30px);
  }
  .section-nav .card-header { padding: 0.9rem 1rem; }
  .section-nav label { display: none; }
  .section-nav ul { position: relative; list-style: none; margin: 0; padding: 0.4rem 0; overflow-y: auto; }
  .section-nav a {
    display: flex;
    justify-content: space-between;
    gap: 0.5rem;
    padding: 0.35rem 1rem;
    border-left: 3px solid transparent;
    font-size: var(--fs-xs);
    overflow-wrap: anywhere;
  }
  .section-nav a:hover { background: var(--bg-hover); text-decoration: none; }
  .section-nav a[aria-current] { border-left-color: var(--accent); background: var(--accent-soft); color: var(--accent-strong); }
  .section-nav a:focus-visible { outline-offset: -2px; }

  .keys { scroll-margin-top: calc(var(--nav-height) + var(--title-height, 0px) + 10px); }
  .marks { display: inline-flex; align-items: center; gap: 0.6rem; font-size: var(--fs-sm); }
  .note, .empty { margin: 0; padding: 0.75rem 1.5rem; font-size: var(--fs-sm); }
  .missing-key { margin: 1rem 1.5rem 0; }
  .group-head { display: flex; align-items: baseline; justify-content: space-between; gap: 1rem; padding: 1.1rem 1.5rem 0.5rem; }
  .group-head h3 { margin: 0; font-size: var(--fs-body); }

  .reference-link { font-size: var(--fs-sm); }

  .key-table { table-layout: fixed; }
  .key-table th.key { width: 23%; }
  .key-table th:is(.type, .default) { width: 12%; }
  .key-table th.readers { width: 19%; }
  .key-table td { overflow-wrap: anywhere; }
  .key a.mono { font-weight: 600; }
  .key-table td.key a.mono, .key-table small, .key-table .readers a { display: block; }
  .key-table td.key .badge { margin: 0.3rem 0.3rem 0 0; }
  .key-table small { font-size: var(--fs-xs); }
  .effect div + div { margin-top: 0.25rem; }
  .links { display: flex; flex-wrap: wrap; align-items: baseline; gap: 0.1rem 0.4rem; }
  tr.unused .effect, tr.unused .type, tr.unused .default { color: var(--text-muted); }
  table.data-table tr.selected td { background: var(--highlight-line); }
  .key-table :global(code) {
    padding: 0.06em 0.3em;
    background: var(--code-literal-bg);
    color: var(--code-literal);
    font-size: 0.9em;
  }
  .key-table :global(a code) { padding: 0; background: none; color: var(--code-link); }
  .key-table small :global(code) { padding: 0; background: none; color: inherit; }

  @media (max-width: 1100px) {
    .topics { columns: 1; }
    .file-layout { grid-template-columns: minmax(0, 1fr); }
    .section-nav { position: static; max-height: none; }
    .section-nav ul, .section-nav .card-header { display: none; }
    .section-nav label { display: flex; align-items: center; gap: 0.75rem; padding: 0.75rem 1rem; }
    .section-nav select { flex: 1; min-width: 0; font-size: var(--fs-sm); }
  }
  /* On a phone each key is a block of its own: name, type and default, effect, source. */
  @media (max-width: 760px) {
    .card-header, .file-list a, .note, .empty, .group-head { padding-left: 1rem; padding-right: 1rem; }
    .card-body { padding: 1rem; }
    .file-list a { grid-template-columns: minmax(0, 1fr); gap: 0; }
    .key-table, .key-table tbody, .key-table tr, .key-table td,
    .hit-table, .hit-table tbody, .hit-table tr, .hit-table td { display: block; }
    .key-table thead, .hit-table thead { display: none; }
    .key-table tr, .hit-table tr { padding: 0.7rem 0; border-bottom: 1px solid var(--border-soft); }
    table.key-table td, table.key-table td:first-child,
    table.hit-table td, table.hit-table td:first-child { padding: 0.12rem 1rem; border: 0; }
    .key-table td:empty { display: none; }
    .key-table td[data-label]::before { content: attr(data-label) ': '; color: var(--text-muted); }
    .key-table .readers a { display: inline; margin-right: 0.6rem; }
    table.data-table tr.selected { background: var(--highlight-line); }
    table.data-table tr.selected td, table.data-table tr:hover td { background: none; }
  }
</style>
