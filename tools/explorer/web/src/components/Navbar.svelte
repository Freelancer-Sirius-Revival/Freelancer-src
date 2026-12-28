<script lang="ts">
  import { onMount } from 'svelte';
  import Icon from './Icon.svelte';
  import Logo from './Logo.svelte';
  import { searchItemIcon } from '../lib/atlas';
  import { loadAtlasSymbolIcons, loadVersions } from '../lib/data';
  import { navigate, symbolHref, routeToHash, type Route } from '../lib/router';
  import { isRetailAddressQuery, matchParts, searchEngine, searchItemHref } from '../lib/search';
  import type { AtlasSymbolIcons, RetailMatchResult, SearchItem, SiteVersions } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    route,
    theme,
    onToggleTheme,
  }: {
    route: Route;
    theme: Theme;
    onToggleTheme: () => void;
  } = $props();

  let query = $state('');
  let open = $state(false);
  let results = $state<SearchItem[]>([]);
  let retailHits = $state<RetailMatchResult[]>([]);
  let activeIdx = $state(0);
  let inputEl: HTMLInputElement | undefined = $state();
  let closeTimer: ReturnType<typeof setTimeout>;
  // Narrow windows show the search field only after the search button is pressed.
  let searchShown = $state(false);
  let symbolIcons = $state<AtlasSymbolIcons>({});
  let site = $state<SiteVersions>({ current: '', versions: [] });

  /** Opens the same page in the other version. */
  function openVersion(select: HTMLSelectElement) {
    const version = site.versions.find((v) => v.name === select.value);
    // Back returns to this page with this version selected.
    select.value = site.current;
    if (version) window.location.assign(new URL(version.url, window.location.href).pathname + window.location.hash);
  }

  function toggleSearch() {
    searchShown = !searchShown;
    if (searchShown) {
      setTimeout(() => inputEl?.focus(), 0);
    }
  }

  let docsReady = false;
  function loadDocs() {
    if (docsReady) return;
    searchEngine.ensureDocuments().then(() => {
      docsReady = true;
      if (open && query.trim()) results = searchEngine.searchText(query, 10);
    }).catch(() => { /* Code search also works with older Explorer data. */ });
  }

  async function onInput() {
    const q = query.trim();
    if (!q) {
      results = [];
      retailHits = [];
      open = false;
      return;
    }
    if (Object.keys(symbolIcons).length === 0) {
      loadAtlasSymbolIcons().then((m) => { symbolIcons = m; });
    }
    await searchEngine.ensureCore();
    if (query.trim() !== q) return;
    if (isRetailAddressQuery(q)) {
      await searchEngine.ensureRetail();
      if (query.trim() !== q) return;
      retailHits = searchEngine.searchRetail(q);
    } else {
      retailHits = [];
    }
    results = searchEngine.searchText(q, 10);
    activeIdx = 0;
    open = true;
    // Load member shard in background for richer results
    if (!searchEngine.hasMembers) {
      searchEngine.ensureMembers().then(() => {
        if (query.trim() === q) {
          results = searchEngine.searchText(q, 10);
        }
      });
    }
  }

  let matchedRetailHits = $derived(retailHits.slice(0, 3).filter((h) => Boolean(h.match)));
  let totalNavItems = $derived(matchedRetailHits.length + results.length);

  function submitSearch() {
    const q = query.trim();
    if (!q) {
      navigate({ view: 'search', query: '' });
      return;
    }
    if (open && totalNavItems > 0) {
      const idx = Math.max(0, Math.min(activeIdx, totalNavItems - 1));
      if (idx < matchedRetailHits.length) {
        const hit = matchedRetailHits[idx];
        open = false;
        navigate({ view: 'symbol', symbolId: hit.match!.symbolId });
        return;
      }
      const chosen = results[idx - matchedRetailHits.length];
      if (chosen) {
        open = false;
        window.location.hash = searchItemHref(chosen);
        return;
      }
    }
    open = false;
    navigate({ view: 'search', query: q });
  }

  function onKeydown(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      open = false;
      searchShown = false;
      inputEl?.blur();
      return;
    }
    if (e.key === 'ArrowDown') {
      e.preventDefault();
      if (totalNavItems > 0) activeIdx = (activeIdx + 1) % totalNavItems;
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      if (totalNavItems > 0) activeIdx = (activeIdx - 1 + totalNavItems) % totalNavItems;
    } else if (e.key === 'Enter') {
      e.preventDefault();
      submitSearch();
    }
  }

  onMount(() => {
    void loadVersions().then((loaded) => { site = loaded; });
    const handler = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
      if (e.key === '/') {
        e.preventDefault();
        searchShown = true;
        setTimeout(() => {
          inputEl?.focus();
          inputEl?.select();
        }, 0);
      }
    };
    window.addEventListener('keydown', handler);
    return () => window.removeEventListener('keydown', handler);
  });
</script>

<header class="navbar">
  <div class="navbar-inner" class:wide={route.view === 'file' || route.view === 'tree'}>
    <a href="#/overview" class="brand" aria-label="Freelancer Code Explorer: architecture overview">
      <Logo size={36} />
    </a>
    <nav class="nav-links" aria-label="Main navigation">
      <a href="#/overview" class:active={route.view === 'overview' || route.view === 'module' || route.view === 'subsystem' || route.view === 'folder'}>
        Architecture
      </a>
      <a
        href="#/atlas"
        class:active={route.view === 'atlas' || route.view === 'subject' || route.view === 'trail' || route.view === 'tree'}
      >
        Systems
      </a>
      <a href="#/guides" class:active={route.view === 'guides' || route.view === 'guide'}>
        Guides
      </a>
      <a href="#/reference" class:active={route.view === 'reference' || route.view === 'types' || route.view === 'ini'}>
        Reference
      </a>
      <a href="#/docs" class:active={route.view === 'doc'}>Docs</a>
    </nav>

    <div class="right-group">
      <div class="search-wrap" class:shown={searchShown}>
        <input
          bind:this={inputEl}
          value={query}
          oninput={(e) => { query = e.currentTarget.value; void onInput(); }}
          onkeydown={onKeydown}
          onfocus={() => { clearTimeout(closeTimer); loadDocs(); if (query.trim()) open = true; }}
          onblur={() => { closeTimer = setTimeout(() => { open = false; searchShown = false; }, 180); }}
          type="search"
          class="input nav-search"
          placeholder="Search code, docs, INI keys or addresses  (/)"
          aria-label="Global search"
        />
        {#if open && (retailHits.length > 0 || results.length > 0)}
          <div class="dropdown card" role="listbox">
            {#if retailHits.length > 0}
              <div class="dd-section">Retail address match (by function start)</div>
              {#each retailHits.slice(0, 3) as hit}
                {#if hit.match}
                  {@const rIdx = matchedRetailHits.indexOf(hit)}
                  <a
                    class="dd-item"
                    class:selected={rIdx === activeIdx}
                    href={symbolHref(hit.match.symbolId)}
                    onmousedown={(e) => { e.preventDefault(); open = false; navigate({ view: 'symbol', symbolId: hit.match!.symbolId }); }}
                  >
                    <span class="badge badge-exe">retail</span>
                    <span class="dd-name mono">{hit.match.name}</span>
                    <span class="dd-sub mono">{hit.module}+{hit.offset} (start {hit.match.hex}, +0x{(hit.delta ?? 0).toString(16)})</span>
                  </a>
                {:else}
                  <div class="dd-item muted">
                    <span class="badge badge-neutral">retail</span>
                    <span>{hit.module}+{hit.offset} ({hit.queryAddress}) — no tagged function at or below this address</span>
                  </div>
                {/if}
              {/each}
            {/if}

            {#if results.length > 0}
              <div class="dd-section">Matches</div>
              {#each results as item, i}
                <a
                  class="dd-item"
                  class:selected={i + matchedRetailHits.length === activeIdx}
                  href={searchItemHref(item)}
                  onmousedown={(e) => { e.preventDefault(); open = false; window.location.hash = searchItemHref(item); }}
                >
                  <span class="dd-icon"><Icon name={searchItemIcon(item, symbolIcons)} size={16} /></span>
                  <span class="badge badge-neutral">{item.kind}</span>
                  {#if item.kind === 'doc' || item.kind === 'guide'}
                    <span class="dd-doc">
                      <span class="dd-name" title={item.name}>{#each matchParts(item.name, query) as part}{#if part.hit}<mark>{part.text}</mark>{:else}{part.text}{/if}{/each}</span>
                      <span class="dd-sub" title={item.sub}>{#each matchParts(item.sub, query) as part}{#if part.hit}<mark>{part.text}</mark>{:else}{part.text}{/if}{/each}</span>
                    </span>
                  {:else}
                    <span class="dd-name mono" title={item.name}>{#each matchParts(item.name, query) as part}{#if part.hit}<mark>{part.text}</mark>{:else}{part.text}{/if}{/each}</span>
                    <span class="dd-sub" title="{item.module} · {item.sub}">{item.module} · {item.sub}</span>
                  {/if}
                </a>
              {/each}
            {/if}
            <a
              class="dd-footer"
              href={routeToHash({ view: 'search', query: query.trim() })}
              onmousedown={(e) => { e.preventDefault(); open = false; navigate({ view: 'search', query: query.trim() }); }}
            >
              Show all results for "{query.trim()}" →
            </a>
          </div>
        {/if}
      </div>

      <button
        class="btn icon-btn search-toggle"
        onclick={toggleSearch}
        title="Search (/)"
        aria-label="Search"
        aria-expanded={searchShown}
      >
        <svg viewBox="0 0 20 20" width="18" height="18" aria-hidden="true">
          <circle cx="8.5" cy="8.5" r="5.5" fill="none" stroke="currentColor" stroke-width="2" />
          <path d="M12.6 12.6 L17 17" stroke="currentColor" stroke-width="2" stroke-linecap="square" />
        </svg>
      </button>
      {#if site.versions.length > 1}
        <span class="version">
          <select
            class="input"
            title="Version of the code and the documentation"
            aria-label="Version of the code and the documentation"
            value={site.current}
            onchange={(e) => openVersion(e.currentTarget)}
          >
            {#each site.versions as version (version.name)}
              <optgroup label={version.group}>
                <option value={version.name}>{version.name}</option>
              </optgroup>
            {/each}
          </select>
          <svg viewBox="0 0 12 8" width="10" height="7" aria-hidden="true">
            <path d="M1.5 1.5 L6 6 L10.5 1.5" fill="none" stroke="currentColor" stroke-width="2" />
          </svg>
        </span>
      {/if}
      <button class="btn theme-btn" onclick={onToggleTheme} title="Toggle light/dark theme" aria-label="Toggle theme">
        <span aria-hidden="true">{theme === 'dark' ? '☀' : '☾'}</span>
        <span class="theme-label">{theme === 'dark' ? 'Light' : 'Dark'}</span>
      </button>
    </div>
  </div>
</header>

<style>
  .navbar {
    position: sticky;
    top: 0;
    z-index: 40;
    background: var(--nav-bg);
    border-bottom: 1px solid var(--border);
  }
  /* Below 1100 px the search field opens from a button. */
  .navbar-inner {
    position: relative;
    max-width: var(--page-max);
    min-height: calc(var(--nav-height) - 1px);
    margin: 0 auto;
    padding: 8px 24px;
    display: flex;
    align-items: center;
    gap: 8px 28px;
  }
  .navbar-inner.wide {
    max-width: var(--page-max-wide);
  }
  .brand {
    display: flex;
    flex-shrink: 0;
    align-items: center;
    min-height: 44px;
    color: inherit;
  }
  .brand:hover {
    text-decoration: none;
  }
  .nav-links {
    display: flex;
    flex-shrink: 0;
    overflow-x: auto;
    white-space: nowrap;
    gap: 4px 22px;
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-nav);
    letter-spacing: var(--ls-display);
    text-transform: uppercase;
  }
  .nav-links a {
    min-height: 44px;
    display: inline-flex;
    align-items: center;
    color: var(--text-lead);
    border-bottom: 2px solid transparent;
    padding-top: 2px;
  }
  .nav-links a:hover {
    color: var(--text-heading);
    text-decoration: none;
  }
  .nav-links a.active {
    color: var(--text-heading);
    border-bottom-color: var(--accent);
  }
  .right-group {
    display: flex;
    align-items: center;
    gap: 10px;
    flex: 1 1 auto;
    justify-content: flex-end;
    min-width: 0;
  }
  .search-wrap {
    position: relative;
    flex: 1 1 auto;
    max-width: 440px;
    min-width: 0;
  }
  .nav-search {
    width: 100%;
    min-height: 44px;
    padding: 0 14px;
  }
  .version {
    position: relative;
    flex-shrink: 0;
    display: flex;
    align-items: center;
  }
  .version select {
    appearance: none;
    /* as wide as the selected version, in browsers that support it */
    field-sizing: content;
    min-height: 44px;
    padding: 0 32px 0 14px;
    font-size: var(--fs-sm);
  }
  .version svg {
    position: absolute;
    right: 14px;
    pointer-events: none;
  }
  .theme-btn,
  .icon-btn {
    min-height: 44px;
    flex-shrink: 0;
  }
  .icon-btn {
    min-width: 44px;
    padding: 0;
  }
  .search-toggle {
    display: none;
  }
  @media (max-width: 1099px) {
    .navbar-inner {
      gap: 8px 18px;
      padding: 8px 16px;
    }
    .nav-links {
      gap: 4px 16px;
    }
    .search-toggle {
      display: inline-flex;
    }
    .theme-btn {
      min-width: 44px;
      padding: 0;
    }
    .theme-label {
      display: none;
    }
    .search-wrap {
      display: none;
      position: absolute;
      top: 100%;
      left: 0;
      right: 0;
      max-width: none;
      padding: 8px 16px 10px;
      background: var(--nav-bg);
      border-bottom: 1px solid var(--border);
    }
    .search-wrap.shown {
      display: block;
    }
    .dropdown {
      left: 16px;
      right: 16px;
    }
  }
  @media (max-width: 740px) {
    :global(:root) {
      --nav-height: 97px;
    }
    .navbar-inner {
      flex-wrap: wrap;
      gap: 0 4px;
      padding: 8px 12px 0;
    }
    .right-group {
      gap: 4px;
    }
    .theme-btn,
    .icon-btn {
      min-width: 40px;
    }
    .version select {
      padding: 0 20px 0 7px;
    }
    .version svg {
      right: 6px;
    }
    .nav-links {
      min-width: 0;
      flex-shrink: 1;
      order: 1;
      flex-basis: 100%;
      justify-content: space-between;
      gap: 4px 8px;
    }
  }
  @media (max-width: 400px) {
    .nav-links {
      font-size: calc(var(--fs-nav) * 0.88);
    }
  }
  .dropdown {
    position: absolute;
    top: calc(100% + 6px);
    left: 0;
    right: 0;
    z-index: 60;
    max-height: 440px;
    overflow-y: auto;
    padding: 0.35rem 0;
    box-shadow: var(--shadow-pop);
  }
  .dd-section {
    padding: 0.4rem 0.85rem 0.25rem;
    font-size: var(--fs-label);
    font-weight: 600;
    color: var(--text-muted);
    letter-spacing: var(--ls-label);
  }
  .dd-item {
    display: flex;
    align-items: center;
    gap: 0.55rem;
    padding: 0.45rem 0.85rem;
    color: var(--text);
    font-size: var(--fs-body);
  }
  .dd-item:hover,
  .dd-item.selected {
    background: var(--accent-soft);
    color: var(--text-heading);
    text-decoration: none;
  }
  .dd-icon {
    display: inline-flex;
    color: var(--accent);
  }
  /* The name keeps its room; module and path give way first. */
  .dd-name {
    flex: 0 1 auto;
    min-width: 0;
    font-weight: 600;
    font-size: var(--fs-sm);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .dd-doc {
    display: grid;
    flex: 1;
    min-width: 0;
  }
  .dd-doc .dd-sub {
    margin-left: 0;
    max-width: none;
    min-width: 0;
  }
  .dd-item mark {
    background: var(--amber-soft);
    color: inherit;
  }
  .dd-sub {
    flex: 0 1000 auto;
    min-width: 3em;
    margin-left: auto;
    color: var(--text-faint);
    font-size: var(--fs-xs);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    max-width: 260px;
  }
  .dd-icon,
  .dd-item :global(.badge) {
    flex-shrink: 0;
  }
  /* Wider than the search field on wide windows, so names and paths fit. */
  @media (min-width: 1100px) {
    .dropdown {
      left: auto;
      width: max(100%, 620px);
    }
  }
  .dd-footer {
    display: block;
    padding: 0.6rem 0.85rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-sm);
    font-weight: 600;
  }
</style>
