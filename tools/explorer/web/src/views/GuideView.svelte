<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import { onMount, tick } from 'svelte';
  import GuideTags from '../components/GuideTags.svelte';
  import FrameViewer from '../components/FrameViewer.svelte';
  import Lightbox, { type LightboxItem } from '../components/Lightbox.svelte';
  import MermaidDiagram from '../components/MermaidDiagram.svelte';
  import MissionBranch from '../components/MissionBranch.svelte';
  import { loadDocument, loadDocumentIndex, loadGuideDetail, loadIniBrowserIndex, loadVersions } from '../lib/data';
  import { guideHeadings, renderGuideMarkdown, repositoryLinesHref, sectionId, sectionOfBlock, setRepositoryRef } from '../lib/guide-headings';
  import { highlightCppLines, highlightIniLines } from '../lib/highlight';
  import { lazyClip, mediaSizeStyle } from '../lib/guide-media';
  import { isRestoring } from '../lib/scroll-memory';
  import { DOCS_INDEX, docHref, fileHref, guideHref, iniHref, symbolHref } from '../lib/router';
  import type { GuideDetail, IniBrowserIndex } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    slug,
    isDoc = false,
    section,
    theme,
  }: {
    slug: string;
    isDoc?: boolean;
    section?: string;
    theme: Theme;
  } = $props();

  let pageHref = $derived(isDoc ? docHref : guideHref);
  let indexPage = $derived(isDoc && slug === DOCS_INDEX);
  let filter = $state('');
  let guide = $state<GuideDetail | null>(null);
  let excerptHtml = $state<Record<number, string[]>>({});
  let error = $state<string | null>(null);
  // The enlarged view: the pictures it steps through and the one shown.
  let lightbox = $state<{ items: LightboxItem[]; index: number } | null>(null);
  let pictures = $derived<LightboxItem[]>(
    guide
      ? guide.blocks.flatMap((b) =>
          b.type === 'media' && b.mediaKind !== 'video'
            ? [{ src: `./data/guides/${b.src}`, alt: b.alt, caption: b.caption }]
            : []
        )
      : []
  );
  let hasFrameBlock = $derived(guide?.blocks.some((b) => b.type === 'frame') ?? false);
  // Table of contents: the headings of levels 2 and 3.
  let tocHeadings = $derived(guide ? guideHeadings(guide).filter((h) => h.depth === 2 || h.depth === 3) : []);
  let visuals = $derived.by(() => {
    const links: { id: string; kind: string; title: string }[] = [];
    const current = guide;
    if (!current) return links;
    const counts = new Map<string, number>();
    current.blocks.forEach((b, i) => {
      if (b.type === 'markdown' || b.type === 'excerpt') return;
      const kind = b.type === 'media' ? b.mediaKind : b.type === 'frame' ? 'frame' : 'diagram';
      const n = (counts.get(kind) ?? 0) + 1;
      counts.set(kind, n);
      const title = sectionOfBlock(current, i)?.text ?? current.title;
      links.push({ id: 'visual-' + i, kind: kind[0].toUpperCase() + kind.slice(1) + ' ' + n, title });
    });
    return links;
  });
  // Pages of the INI reference link to their files in the INI browser, if the data has it.
  let iniPage = $derived(isDoc && slug.startsWith('docs/ini/'));
  let iniIndex = $state.raw<IniBrowserIndex>();
  $effect(() => {
    if (iniPage) loadIniBrowserIndex().then((d) => { iniIndex = d; }).catch(() => {});
  });
  let iniFiles = $derived(
    iniPage ? (iniIndex?.topics.flatMap((t) => t.files).filter((f) => f.documents.includes(slug)) ?? []) : []
  );
  let activeHeading = $state<string | null>(null);
  let contentsOpen = $state(false);
  let windowWidth = $state(window.innerWidth);
  let pageHeader: HTMLElement | undefined = $state();
  let pageTitle: HTMLHeadingElement | undefined = $state();
  let sideToc = $derived(tocHeadings.length > 0 && windowWidth >= 1100);
  let outline: HTMLElement | undefined = $state();
  let articleEl: HTMLElement | undefined = $state();

  $effect(() => {
    guide = null;
    excerptHtml = {};
    error = null;
    lightbox = null;
    let cancelled = false;
    contentsOpen = false;
    filter = '';
    // Read before the wait: the effect follows only what it reads at once.
    const page = slug;
    const load = isDoc ? loadDocument : loadGuideDetail;
    // The links to files on GitHub need the version.
    const request = loadVersions().then((site) => {
      setRepositoryRef(site.current);
      return load(page);
    });
    request
      .then((d) => { if (!cancelled) guide = d; })
      .catch((e) => { if (!cancelled) error = e instanceof Error ? e.message : String(e); });
    return () => { cancelled = true; };
  });

  $effect(() => {
    const gd = guide;
    const t = theme;
    if (!gd) return;
    let cancelled = false;
    gd.blocks.forEach((blk, idx) => {
      if (blk.type === 'excerpt') {
        const highlighted = blk.file.toLowerCase().endsWith('.ini')
          ? Promise.resolve(highlightIniLines(blk.code))
          : highlightCppLines(blk.code, t, undefined, blk.startLine);
        highlighted.then((lines) => {
          if (!cancelled) excerptHtml = { ...excerptHtml, [idx]: lines };
        });
      }
    });
    return () => { cancelled = true; };
  });

  // A section named in the address is scrolled to when the guide is drawn. Excerpts, diagrams
  // and images change the page height while they load, so the scroll repeats on every resize of
  // the article until the reader scrolls or two seconds have passed.
  let pendingSection: string | null = null;
  let pendingUntil = 0;

  function scrollToSection(id: string) {
    document.getElementById(id)?.scrollIntoView({ block: 'start' });
  }

  function followSection(id: string) {
    pendingSection = id;
    pendingUntil = performance.now() + 2000;
    scrollToSection(id);
  }

  function stopFollowing() {
    pendingSection = null;
  }

  // Back and Forward restore the saved place instead (lib/scroll-memory.ts).
  $effect(() => {
    if (!guide || !section || isRestoring()) return;
    const target = sectionId(guide, section);
    tick().then(() => followSection(target));
  });

  $effect(() => {
    const el = articleEl;
    if (!el) return;
    const observer = new ResizeObserver(() => {
      if (!pendingSection) return;
      if (performance.now() > pendingUntil) {
        pendingSection = null;
        return;
      }
      scrollToSection(pendingSection);
    });
    observer.observe(el);
    if (pageHeader) observer.observe(pageHeader);
    return () => observer.disconnect();
  });

  function leaveSection() {
    stopFollowing();
    contentsOpen = false;
    if (section) window.location.hash = pageHref(slug);
  }

  function updateActiveHeading() {
    if (!pageHeader) return;
    const headerBottom = pageHeader.getBoundingClientRect().bottom;
    const limit = headerBottom + 32;
    let current: string | null = tocHeadings[0]?.id ?? null;
    for (const h of tocHeadings) {
      const el = document.getElementById(h.id);
      if (!el) continue;
      if (el.getBoundingClientRect().top > limit) break;
      current = h.id;
    }
    activeHeading = current;
  }

  $effect(() => {
    const nav = outline;
    const id = activeHeading;
    if (!nav || !id || (!sideToc && !contentsOpen)) return;
    tick().then(() => {
      const link = nav.querySelector('[aria-current="location"]');
      if (!link) return;
      const item = link.getBoundingClientRect();
      const bounds = nav.getBoundingClientRect();
      if (item.top < bounds.top) nav.scrollTop += item.top - bounds.top;
      if (item.bottom > bounds.bottom) nav.scrollTop += item.bottom - bounds.bottom;
    });
  });

  function selectHeading(id: string) {
    contentsOpen = false;
    followSection(id);
  }

  onMount(() => {
    let frame = 0;
    const onScroll = () => {
      if (frame) return;
      frame = requestAnimationFrame(() => {
        frame = 0;
        updateActiveHeading();
      });
    };
    window.addEventListener('resize', onScroll);
    window.addEventListener('scroll', onScroll, { passive: true });
    window.addEventListener('wheel', stopFollowing, { passive: true });
    window.addEventListener('touchstart', stopFollowing, { passive: true });
    window.addEventListener('keydown', stopFollowing);
    return () => {
      window.removeEventListener('resize', onScroll);
      window.removeEventListener('scroll', onScroll);
      window.removeEventListener('wheel', stopFollowing);
      window.removeEventListener('touchstart', stopFollowing);
      window.removeEventListener('keydown', stopFollowing);
      if (frame) cancelAnimationFrame(frame);
    };
  });

  $effect(() => {
    if (guide) tick().then(updateActiveHeading);
  });

  function excerptFileHref(blockIndex: number, file: string, startLine: number, endLine: number): string {
    const from = guide ? sectionOfBlock(guide, blockIndex) : undefined;
    return fileHref(file, startLine, endLine, { guide: slug, section: from?.id });
  }

  function onProseClick(e: MouseEvent) {
    const target = e.target as HTMLElement | null;
    if (target && target.tagName === 'IMG') {
      const img = target as HTMLImageElement;
      const src = img.getAttribute('src');
      if (src) {
        lightbox = { items: [{ src, alt: img.alt || 'Guide illustration', caption: img.alt || undefined }], index: 0 };
      }
    }
  }
</script>

<svelte:window bind:innerWidth={windowWidth} onkeydown={(e) => { if (e.key === 'Escape') contentsOpen = false; }} />

{#snippet outlineLinks()}
  <nav class="guide-toc" aria-label="On this page" bind:this={outline}>
    {#if sideToc}<div class="toc-title">On this page</div>{/if}
    {#each tocHeadings as h}
      <a
        href={pageHref(slug, h.id)}
        class:sub={h.depth === 3}
        aria-current={activeHeading === h.id ? 'location' : undefined}
        onclick={() => selectHeading(h.id)}
      >{h.text}</a>
    {/each}
  </nav>
{/snippet}

<PageHeader heading={pageTitle} bind:header={pageHeader} onback={leaveSection}
  maxWidth={hasFrameBlock ? 'none' : sideToc ? 'calc(1000px + 2rem + 240px)' : '1000px'}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  {#if !indexPage}
    <a href={isDoc ? '#/docs' : '#/guides'}>{isDoc ? 'Docs' : 'Guides'}</a>
    <span class="sep">/</span>
  {/if}
  <span aria-current="page">{guide?.title ?? (indexPage ? 'Docs' : slug)}</span>
  {#snippet actions()}
    {#if tocHeadings.length && !sideToc}
      <details class="guide-contents" bind:open={contentsOpen}>
        <summary>Contents</summary>
        {@render outlineLinks()}
      </details>
    {/if}
  {/snippet}
</PageHeader>

{#if error && /HTTP 404/.test(error)}
  <div class="card card-body guide-missing">
    <h2>{isDoc ? 'Document' : 'Guide'} not found</h2>
    <p class="muted">Could not find <code class="mono">{slug}</code> in the Explorer data.</p>
    <a class="btn" href={isDoc ? '#/docs' : '#/guides'}>{isDoc ? 'All docs' : 'All guides'}</a>
  </div>
{:else if error}
  <div class="notice-banner">{error}</div>
{:else if !guide}
  <p class="muted">Loading…</p>
{:else}
  <div class="guide-layout" class:has-frame={hasFrameBlock} class:side-toc={sideToc}
    style:--reader-top="calc(var(--nav-height) + var(--title-height))">
  <article class="guide-article card hud" class:has-frame={hasFrameBlock} bind:this={articleEl}>
    <div class="card-body">
      <h1 class="guide-title" bind:this={pageTitle} tabindex="-1">{guide.title}</h1>
      {#if guide.summary}<p class="guide-summary">{guide.summary}</p>{/if}
      {#if guide.tags?.length}
        <div class="guide-tags"><GuideTags tags={guide.tags} /></div>
      {/if}
      {#if iniPage && iniIndex}
        <nav class="ini-files" aria-label="INI files of this page">
          <span class="eyebrow">INI browser</span>
          {#each iniFiles.slice(0, 12) as f}<a class="chip" href={iniHref(f.id)} title={f.title}>{f.name.split(',')[0]}</a>{/each}
          <a class="btn" href="#/ini">All INI files</a>
        </nav>
      {/if}
      {#if !isDoc && guide.schematic}
        <button
          type="button"
          class="guide-schematic"
          onclick={() => {
            lightbox = {
              items: [{ src: `./data/guides/${guide!.schematic}`, alt: `Overview schematic for ${guide!.title}`, caption: guide!.summary }],
              index: 0,
            };
          }}
          title="Click to enlarge schematic"
        >
          <img src="./data/guides/{guide.schematic}" alt="Overview schematic for {guide.title}" />
        </button>
      {/if}
      {#if indexPage}
        {#await loadDocumentIndex() then index}
          <div class="doc-search">
            <input class="input" type="search" bind:value={filter}
              placeholder="Find a document by title or path" aria-label="Find a document by title or path" />
            {#if filter.trim()}
              {@const query = filter.trim().toLowerCase()}
              <div class="doc-results">
                {#each index.pages.filter(p => p.sourcePath !== DOCS_INDEX && (p.title + ' ' + p.sourcePath).toLowerCase().includes(query)) as page}
                  <a href={docHref(page.sourcePath)}>{page.title}<small class="mono muted">{page.sourcePath}</small></a>
                {:else}
                  <p class="muted">No matching documents.</p>
                {/each}
              </div>
            {/if}
          </div>
        {/await}
      {/if}

      {#if visuals.length}
        <select class="input visual-jump" aria-label="Jump to a visual example"
          onchange={(event) => {
            const id = event.currentTarget.value;
            event.currentTarget.selectedIndex = 0;
            if (!id) return;
            window.location.hash = pageHref(slug, id);
            followSection(id);
          }}>
          <option value="">Visual examples ({visuals.length})</option>
          {#each visuals as link}
            <option value={link.id}>{link.kind} / {link.title}</option>
          {/each}
        </select>
      {/if}

      {#if guide.symbols.length > 0}
        <div class="sym-bar">
          <span class="eyebrow">Key symbols</span>
          {#each guide.symbols as s}
            <a class="chip" href={symbolHref(s.symbolId)}>{s.name}</a>
          {/each}
        </div>
      {/if}

      <div class="guide-body">
        {#each guide.blocks as blk, idx}
          {#if blk.type === 'markdown'}
            <!-- svelte-ignore a11y_click_events_have_key_events -->
            <!-- svelte-ignore a11y_no_static_element_interactions -->
            <div class="md-prose" class:reference={isDoc} onclick={onProseClick}>
              {@html renderGuideMarkdown(guide, idx, (id) => pageHref(slug, id))}
            </div>
          {:else if blk.type === 'mermaid'}
            <div id="visual-{idx}"><MermaidDiagram code={blk.code} anchors={blk.anchors} {theme} /></div>
          {:else if blk.type === 'mission-branch'}
            <div id="visual-{idx}"><MissionBranch block={blk} /></div>
          {:else if blk.type === 'excerpt'}
            <div class="excerpt-box card">
              <div class="card-header">
                <span class="mono excerpt-title">
                  {#if blk.symbolId}
                    <a href={symbolHref(blk.symbolId)}><strong>{blk.symbolName}</strong></a>
                  {:else}
                    <strong>{blk.symbolName}</strong>
                  {/if}
                  <span class="faint"> — {blk.file}:{blk.startLine}–{blk.endLine}</span>
                </span>
                {#if blk.noPage}
                  <a class="btn" href={repositoryLinesHref(blk.file, blk.startLine, blk.endLine)}>Open on GitHub →</a>
                {:else}
                  <a class="btn" href={excerptFileHref(idx, blk.file, blk.startLine, blk.endLine)}>Open in file →</a>
                {/if}
              </div>
              {#if blk.caption}
                <div class="excerpt-cap muted">{blk.caption}</div>
              {/if}
              <div style="overflow-x: auto;">
                {#if excerptHtml[idx]}
                  <table class="code-table">
                    <tbody>
                      {#each excerptHtml[idx] as html, li}
                        <tr>
                          <td class="ln">{blk.startLine + li}</td>
                          <td class="code-line">{@html html || ' '}</td>
                        </tr>
                      {/each}
                    </tbody>
                  </table>
                {:else}
                  <pre class="mono excerpt-plain">{blk.code}</pre>
                {/if}
              </div>
            </div>
          {:else if blk.type === 'media'}
            <figure id="visual-{idx}" class="media-box card">
              <div class="media-viewport">
                {#if blk.mediaKind === 'video'}
                  <video
                    class="guide-video"
                    style={mediaSizeStyle(blk)}
                    use:lazyClip={`./data/guides/${blk.src}`}
                    preload="none"
                    loop
                    muted
                    playsinline
                    controls
                    aria-label={blk.alt}
                  ></video>
                {:else}
                  <button
                    type="button"
                    class="media-zoom-btn"
                    class:sized={blk.width && blk.height}
                    style={mediaSizeStyle(blk)}
                    title="Enlarge"
                    aria-label="Enlarge: {blk.alt}"
                    onclick={() => {
                      const src = `./data/guides/${blk.src}`;
                      lightbox = { items: pictures, index: Math.max(0, pictures.findIndex((p) => p.src === src)) };
                    }}
                  >
                    <img
                      class="guide-image"
                      src="./data/guides/{blk.src}"
                      alt={blk.alt}
                      width={blk.width}
                      height={blk.height}
                      loading="lazy"
                    />
                    <span class="zoom-mark" aria-hidden="true">
                      <svg viewBox="0 0 16 16" width="14" height="14"><path d="M9.5 2.5h4v4M13.5 2.5 9 7M6.5 13.5h-4v-4M2.5 13.5 7 9" fill="none" stroke="currentColor" stroke-width="1.5" /></svg>
                      Enlarge
                    </span>
                  </button>
                {/if}
              </div>
              {#if blk.caption || blk.symbols.length > 0 || blk.recipe}
                <figcaption class="media-meta">
                  {#if blk.caption}
                    <div class="media-caption">{blk.caption}</div>
                  {/if}
                  {#if blk.symbols.length > 0 || blk.recipe}
                    <div class="media-links">
                      {#if blk.symbols.length > 0}
                        <span class="eyebrow">Symbols</span>
                        {#each blk.symbols as s}
                          <a class="chip" href={symbolHref(s.symbolId)}>{s.name}</a>
                        {/each}
                      {/if}
                      {#if blk.recipe}
                        <span class="media-recipe mono faint">
                          Capture recipe:
                          {#if blk.recipe.startsWith('src/')}
                            <a href={fileHref(blk.recipe)}>{blk.recipe}</a>
                          {:else}
                            <code>{blk.recipe}</code>
                          {/if}
                        </span>
                      {/if}
                    </div>
                  {/if}
                </figcaption>
              {/if}
            </figure>
          {:else if blk.type === 'frame'}
            <div id="visual-{idx}"><FrameViewer block={blk} {theme} /></div>
          {/if}
        {/each}
      </div>
      <p class="muted mono" style="overflow-wrap: anywhere">{guide.sourcePath}</p>
    </div>
  </article>
  {#if sideToc}
    {@render outlineLinks()}
  {/if}
  </div>
{/if}

{#if lightbox}
  <Lightbox items={lightbox.items} bind:index={lightbox.index} onClose={() => { lightbox = null; }} />
{/if}

<style>
  .guide-article {
    max-width: 1000px;
    margin-left: auto;
    margin-right: auto;
  }
  .guide-missing {
    max-width: 1000px;
    margin: 0 auto;
  }
  .guide-layout {
    --section-offset: calc(var(--reader-top) + 16px);
  }
  .guide-contents summary {
    cursor: pointer;
    line-height: 42px;
    font-size: var(--fs-sm);
    font-weight: 600;
    color: var(--accent-text);
    white-space: nowrap;
  }
  .guide-contents .guide-toc {
    position: absolute;
    inset: 100% 0 auto;
    background: var(--bg-elev);
    border: 1px solid var(--border);
    padding: 0.75rem 1rem;
    max-height: min(60vh, calc(100dvh - var(--nav-height) - var(--title-height) - 16px));
  }
  .guide-contents a {
    padding: 0.5rem 0;
  }
  /* Contents list beside the guide; the guide column narrows to make room for it. */
  .guide-layout.side-toc {
    display: grid;
    grid-template-columns: minmax(0, 1000px) 240px;
    justify-content: center;
    gap: 2rem;
    align-items: start;
  }
  .guide-layout.side-toc.has-frame {
    grid-template-columns: minmax(0, 1fr) 240px;
  }
  .guide-layout.side-toc .guide-article {
    margin: 0;
  }
  .guide-toc {
    position: sticky;
    top: calc(var(--reader-top) + 16px);
    max-height: calc(100vh - var(--reader-top) - 32px);
    overflow-y: auto;
    overflow-wrap: anywhere;
    overscroll-behavior: contain;
    padding: 0.2rem 0 0.2rem 1rem;
    border-left: 1px solid var(--border);
    font-size: var(--fs-sm);
    line-height: 1.4;
  }
  .toc-title {
    margin-bottom: 0.6rem;
    font-weight: 600;
    font-size: var(--fs-label);
    color: var(--text-muted);
  }
  .guide-toc a {
    display: block;
    padding: 0.28rem 0;
    color: var(--text-muted);
  }
  .guide-toc a.sub {
    padding-left: 0.9rem;
    font-size: var(--fs-xs);
  }
  .guide-toc a:hover {
    color: var(--text-heading);
    text-decoration: none;
  }
  .guide-toc a[aria-current] {
    color: var(--accent-strong);
    font-weight: 600;
    position: relative;
  }
  .guide-toc a[aria-current]::before {
    content: '';
    position: absolute;
    left: -1rem;
    inset-block: 0.2rem;
    width: 3px;
    background: var(--accent);
  }
  .guide-article > .card-body {
    padding: 1.75rem 2rem 2rem;
  }
  .guide-article.has-frame {
    max-width: none;
  }
  @media (max-width: 640px) {
    .guide-article > .card-body {
      padding: 1.25rem 1rem 1.5rem;
    }
  }
  .visual-jump { max-width: 100%; margin-bottom: 1rem; }
  .guide-body > [id] { scroll-margin-top: var(--section-offset); }
  .ini-files {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem;
    margin: 0 0 1.25rem;
  }
  .guide-title {
    overflow-wrap: anywhere;
    margin: 0 0 0.6rem;
    font-size: var(--fs-guide-h1);
  }
  .doc-search {
    margin: 1rem 0;
  }
  .doc-search input { width: 100%; }
  .doc-results {
    max-height: 45vh;
    overflow: auto;
  }
  .doc-results a {
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    gap: 0.25rem 1rem;
    padding: 0.65rem 0;
    border-bottom: 1px solid var(--border-soft);
    overflow-wrap: anywhere;
  }
  .guide-summary {
    margin: 0 0 1.25rem;
    color: var(--text-lead);
    font-size: var(--fs-lead);
  }
  .guide-tags { margin-bottom: 1.25rem; }
  .guide-schematic {
    display: block;
    width: 100%;
    max-width: 720px;
    padding: 0;
    margin: 0 0 1.4rem;
    border: 1px solid var(--border);
    background: var(--bg-muted);
    overflow: hidden;
    cursor: zoom-in;
    transition: border-color 0.15s ease;
  }
  .guide-schematic:hover,
  .guide-schematic:focus-visible {
    border-color: var(--accent);
  }
  .guide-schematic img {
    display: block;
    width: 100%;
    height: auto;
    aspect-ratio: 16 / 9;
    object-fit: contain;
  }
  .sym-bar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem;
    padding: 0.8rem 1rem;
    background: var(--bg-muted);
    border: 1px solid var(--border-soft);
    margin-bottom: 1.5rem;
  }
  .sym-bar .eyebrow {
    margin-right: 0.4rem;
  }
  /* Guide text: a reading measure of about 75 characters. */
  .md-prose {
    max-width: 40em;
    color: var(--text);
    font-size: var(--fs-prose);
  }
  /* The INI and module references have wide tables. Keep prose at the guide measure. */
  .md-prose.reference { max-width: none; }
  .reference :global(:is(p, ul, ol, blockquote)) { max-width: 40em; }
  .reference :global(td) {
    min-width: 7em;
    overflow-wrap: anywhere;
  }
  /* Keep linked headings and table entries below the fixed navigation bar. */
  .md-prose :global([id]) {
    scroll-margin-top: var(--section-offset);
  }
  .md-prose :global(.heading-anchor) {
    margin-left: 0.4em;
    color: var(--text-faint);
    font-weight: 400;
    text-decoration: none;
    opacity: 0;
  }
  .md-prose :global(:is(h1, h2, h3, h4, h5, h6):hover .heading-anchor),
  .md-prose :global(.heading-anchor:focus-visible) {
    opacity: 1;
  }
  .md-prose :global(h2) {
    margin: 2.6rem 0 0.8rem;
    padding-bottom: 0.45rem;
    border-bottom: 1px solid var(--border);
    font-size: var(--fs-guide-h2);
  }
  .md-prose :global(h3) {
    margin: 2.1rem 0 0.55rem;
    font-size: var(--fs-guide-h3);
    font-weight: 600;
  }
  .md-prose :global(h4) {
    margin: 1.7rem 0 0.4rem;
    font-size: var(--fs-guide-h4);
    font-weight: 600;
    color: var(--accent-text);
  }
  .md-prose :global(strong) {
    color: var(--text-heading);
  }
  .md-prose :global(p),
  .md-prose :global(li) {
    line-height: var(--lh-prose);
  }
  .md-prose :global(p) {
    margin: 0.75rem 0;
  }
  .md-prose :global(ul),
  .md-prose :global(ol) {
    padding-left: 1.4rem;
  }
  .md-prose :global(li::marker) {
    color: var(--amber);
  }
  .md-prose :global(blockquote) {
    margin: 1rem 0;
    padding: 0.6rem 1rem;
    border-left: 3px solid var(--amber);
    background: var(--bg-muted);
  }
  /* Inline code: a literal is an amber chip without a border; a name that links into the
     explorer is link-coloured and underlined, without a chip. Neither changes the line height. */
  .md-prose :global(code) {
    padding: 0.06em 0.3em;
    background: var(--code-literal-bg);
    color: var(--code-literal);
    font-size: 0.84em;
  }
  .md-prose :global(a:has(> code)) {
    color: var(--code-link);
    text-decoration: underline;
    text-decoration-thickness: 1px;
    text-underline-offset: 0.22em;
    text-decoration-color: color-mix(in srgb, currentColor 45%, transparent);
  }
  .md-prose :global(a:has(> code):hover) {
    color: var(--accent-strong);
    text-decoration-color: currentColor;
  }
  .md-prose :global(a code) {
    padding: 0;
    background: none;
    color: inherit;
  }
  .md-prose :global(pre) {
    padding: 1rem 1.1rem;
    background: var(--bg-code);
    border: 1px solid var(--border-soft);
    overflow-x: auto;
    font-size: var(--fs-sm);
    line-height: var(--lh-code);
  }
  .md-prose :global(pre code) {
    padding: 0;
    border: none;
    background: none;
    font-size: inherit;
  }
  /* A table wider than the column scrolls in its own box; the page keeps the window's width. */
  .md-prose :global(table) {
    display: block;
    max-width: 100%;
    overflow-x: auto;
    border-collapse: collapse;
    font-size: var(--fs-body);
    margin: 1rem 0;
  }
  .md-prose :global(th),
  .md-prose :global(td) {
    padding: 0.45rem 0.75rem;
    border: 1px solid var(--border-soft);
    text-align: left;
  }
  /* The lists of the Docs page: a link per line with the path of its file. */
  .md-prose :global(ul.linked-files) {
    max-width: none;
    margin: 0;
    padding: 0;
    list-style: none;
  }
  .md-prose :global(ul.linked-files li) {
    display: flex;
    flex-wrap: wrap;
    align-items: baseline;
    justify-content: space-between;
    gap: 0 1.5rem;
  }
  @media (max-width: 700px) {
    .md-prose :global(ul.linked-files li) { flex-direction: column; }
  }
  .md-prose :global(ul.linked-files small) {
    color: var(--text-muted);
    font-family: var(--font-mono);
  }
  .md-prose :global(th) {
    font-weight: 600;
    font-size: var(--fs-sm);
    color: var(--text-muted);
    background: var(--bg-muted);
  }
  .md-prose :global(img) {
    max-width: 100%;
    height: auto;
    border: 1px solid var(--border);
    cursor: zoom-in;
    display: block;
    margin: 0.75rem 0;
  }
  .excerpt-box {
    margin: 1.25rem 0;
  }
  .excerpt-box .card-header {
    background: var(--bg-muted);
  }
  .excerpt-title {
    min-width: 0;
    font-size: var(--fs-xs);
    overflow-wrap: anywhere;
  }
  /* Long names and paths break on a narrow window instead of widening the page (tables keep
     their column widths and scroll). */
  .guide-body {
    overflow-wrap: break-word;
  }
  .sym-bar .chip,
  .media-links .chip {
    max-width: 100%;
    overflow-wrap: anywhere;
  }
  .excerpt-plain {
    padding: 0.75rem 1rem;
    margin: 0;
    font-size: var(--fs-sm);
  }
  .excerpt-cap {
    padding: 0.5rem 1rem;
    font-size: var(--fs-sm);
    border-bottom: 1px solid var(--border-soft);
  }
  .media-box {
    margin: 1.4rem 0;
  }
  .media-viewport {
    background: var(--graph-bg);
    display: flex;
    justify-content: center;
    align-items: center;
    padding: 0.75rem;
  }
  .media-zoom-btn {
    position: relative;
    border: none;
    background: transparent;
    padding: 0;
    margin: 0;
    cursor: zoom-in;
    display: inline-flex;
    max-width: 100%;
  }
  .guide-image,
  .guide-video {
    max-width: 100%;
    max-height: 540px;
    height: auto;
    display: block;
  }
  /* A picture or clip whose size the generator recorded keeps its box while it loads. */
  .media-zoom-btn.sized .guide-image {
    width: 100%;
  }
  .guide-video[style] {
    max-height: none;
    background: #000;
  }
  /* The mark that says a picture opens enlarged, shown on pointing and on keyboard focus. */
  .zoom-mark {
    position: absolute;
    top: 0.5rem;
    right: 0.5rem;
    display: inline-flex;
    align-items: center;
    gap: 0.35rem;
    padding: 0.25rem 0.55rem;
    background: rgba(3, 7, 14, 0.78);
    color: #f1f5f9;
    font-size: var(--fs-xs);
    font-weight: 600;
    opacity: 0;
    transition: opacity 0.12s;
    pointer-events: none;
  }
  .media-zoom-btn:hover .zoom-mark,
  .media-zoom-btn:focus-visible .zoom-mark {
    opacity: 1;
  }
  @media (hover: none) {
    .zoom-mark {
      opacity: 1;
    }
  }
  .media-meta {
    padding: 0.7rem 1rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
    display: flex;
    flex-direction: column;
    gap: 0.55rem;
  }
  .media-caption {
    color: var(--text);
    line-height: var(--lh-ui);
  }
  .media-links {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.45rem;
    font-size: var(--fs-sm);
  }
  .media-recipe {
    margin-left: auto;
    min-width: 0;
    overflow-wrap: anywhere;
  }
  .media-recipe code {
    padding: 0.08rem 0.3rem;
    background: var(--bg-elev);
  }
</style>
