<script lang="ts">
  import { onMount } from 'svelte';
  import Navbar from './components/Navbar.svelte';
  import SymbolPreview from './components/SymbolPreview.svelte';
  // Each view is its own chunk, so a page loads only the code it shows (the graph and diagram
  // libraries come with the views that draw them).
  const views = {
    overview: () => import('./views/OverviewView.svelte'),
    module: () => import('./views/ModuleView.svelte'),
    subsystem: () => import('./views/SubsystemView.svelte'),
    folder: () => import('./views/FolderView.svelte'),
    file: () => import('./views/FileView.svelte'),
    symbol: () => import('./views/SymbolView.svelte'),
    search: () => import('./views/SearchView.svelte'),
    guides: () => import('./views/GuidesIndexView.svelte'),
    guide: () => import('./views/GuideView.svelte'),
    doc: () => import('./views/GuideView.svelte'),
    reference: () => import('./views/ReferenceView.svelte'),
    types: () => import('./views/TypesView.svelte'),
    ini: () => import('./views/IniView.svelte'),
    atlas: () => import('./views/AtlasView.svelte'),
    subject: () => import('./views/SubjectView.svelte'),
    trail: () => import('./views/TrailView.svelte'),
    tree: () => import('./views/TreeView.svelte'),
  };
  import { loadOverview } from './lib/data';
  import { parseHash, type Route } from './lib/router';
  import { installScrollMemory, restoreScroll, savedScroll, stopRestore } from './lib/scroll-memory';
  import { applyTheme, getInitialTheme, type Theme } from './lib/theme';
  import type { OverviewData } from './lib/types';

  // Applied before any child renders, so graphs that read the theme variables see the right values.
  const initialTheme = getInitialTheme();
  applyTheme(initialTheme);

  let theme = $state<Theme>(initialTheme);
  const initialRoute = parseHash(window.location.hash);
  // The first view's code loads alongside the overview data.
  void views[initialRoute.view]();
  let route = $state<Route>(initialRoute);
  let overview = $state<OverviewData | null>(null);
  let overviewError = $state<string | null>(null);

  function toggleTheme() {
    const next: Theme = theme === 'dark' ? 'light' : 'dark';
    applyTheme(next);
    theme = next;
  }

  onMount(() => {
    if (!window.location.hash) {
      window.location.hash = '#/overview';
    }
    const stopScrollMemory = installScrollMemory();
    // A reload returns to the place the page was left at.
    const reloaded = savedScroll();
    if (reloaded !== null) restoreScroll(reloaded);

    const onHash = () => {
      // A late resize must not restore the previous page's position on the new page.
      stopRestore();
      const next = parseHash(window.location.hash);
      // Back and Forward return to the saved place of the entry. A new page starts at the top;
      // moving within one file, guide, trail or INI file keeps the position and the view scrolls itself.
      const saved = savedScroll();
      const sameFile = route.view === 'file' && next.view === 'file' && route.path === next.path;
      const sameGuide = (route.view === 'guide' || route.view === 'doc') && route.view === next.view && route.slug === next.slug;
      const sameTrail = route.view === 'trail' && next.view === 'trail' && route.slug === next.slug;
      const sameIniFile = route.view === 'ini' && next.view === 'ini' && !!next.file && route.file === next.file;
      route = next;
      if (saved !== null) {
        restoreScroll(saved);
      } else if (!sameFile && !sameGuide && !sameTrail && !sameIniFile) {
        window.scrollTo({ top: 0 });
      }
    };
    window.addEventListener('hashchange', onHash);

    loadOverview()
      .then((d) => { overview = d; })
      .catch((e) => { overviewError = e instanceof Error ? e.message : String(e); });

    return () => {
      window.removeEventListener('hashchange', onHash);
      stopScrollMemory();
    };
  });
</script>

<Navbar {route} {theme} onToggleTheme={toggleTheme} />

<main class="container" class:wide={route.view === 'file' || route.view === 'tree'}>
  {#if route.view === 'overview'}
    {#if overviewError}
      <div class="notice-banner">
        Could not load explorer model: {overviewError}. Run <code>python -m tools.explorer.generator extract</code> first.
      </div>
    {:else if !overview}
      <p class="muted">Loading architecture overview…</p>
    {:else}
      {#await views.overview() then { default: OverviewView }}
        <OverviewView {overview} initialProcess={route.process} {theme} />
      {/await}
    {/if}
  {:else if route.view === 'module'}
    {#await views.module() then { default: ModuleView }}<ModuleView moduleName={route.module} />{/await}
  {:else if route.view === 'subsystem'}
    {#await views.subsystem() then { default: SubsystemView }}<SubsystemView moduleName={route.module} subPath={route.path} />{/await}
  {:else if route.view === 'folder'}
    {#await views.folder() then { default: FolderView }}<FolderView path={route.path} />{/await}
  {:else if route.view === 'file'}
    {#await views.file() then { default: FileView }}
      <FileView
        filePath={route.path}
        highlightLine={route.line}
        highlightEndLine={route.endLine}
        fromGuide={route.guide}
        fromSection={route.section}
        fromTrail={route.trail}
        fromStep={route.step}
        {theme}
      />
    {/await}
  {:else if route.view === 'symbol'}
    {#await views.symbol() then { default: SymbolView }}<SymbolView symbolId={route.symbolId} {theme} />{/await}
  {:else if route.view === 'search'}
    {#await views.search() then { default: SearchView }}
      <SearchView initialQuery={route.query} initialTab={route.tab} initialIniId={route.ini} />
    {/await}
  {:else if route.view === 'guides'}
    {#await views.guides() then { default: GuidesIndexView }}<GuidesIndexView {route} />{/await}
  {:else if route.view === 'guide' || route.view === 'doc'}
    {#await views.guide() then { default: GuideView }}<GuideView isDoc={route.view === 'doc'} slug={route.slug} section={route.section} {theme} />{/await}
  {:else if route.view === 'reference'}
    {#await views.reference() then { default: ReferenceView }}<ReferenceView />{/await}
  {:else if route.view === 'types'}
    {#await views.types() then { default: TypesView }}<TypesView {route} />{/await}
  {:else if route.view === 'ini'}
    {#await views.ini() then { default: IniView }}<IniView {route} />{/await}
  {:else if route.view === 'atlas'}
    {#await views.atlas() then { default: AtlasView }}<AtlasView />{/await}
  {:else if route.view === 'subject'}
    {#await views.subject() then { default: SubjectView }}<SubjectView slug={route.slug} />{/await}
  {:else if route.view === 'trail'}
    {#await views.trail() then { default: TrailView }}<TrailView slug={route.slug} step={route.step} {theme} />{/await}
  {:else if route.view === 'tree'}
    {#await views.tree() then { default: TreeView }}<TreeView slug={route.slug} />{/await}
  {/if}
</main>

{#if route.view === 'file' || route.view === 'symbol' || route.view === 'trail'}
  <SymbolPreview {theme} />
{/if}
