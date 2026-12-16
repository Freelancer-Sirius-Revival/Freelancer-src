<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import Icon from '../components/Icon.svelte';
  import { atlasInline, atlasMarkdown } from '../lib/atlas';
  import { loadAtlasTrail, loadFileDetail } from '../lib/data';
  import { highlightCppLines, codeSpans } from '../lib/highlight';
  import { fileHref, moduleHref, navigate, subjectHref, symbolHref, trailHref } from '../lib/router';
  import type { AtlasTrail } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let { slug, step, theme }: { slug: string; step: number; theme: Theme } = $props();

  let trail = $state<AtlasTrail | null>(null);
  let error = $state<string | null>(null);
  let codeLines = $state<string[]>([]);

  $effect(() => {
    const target = slug;
    trail = null;
    error = null;
    let cancelled = false;
    loadAtlasTrail(target)
      .then((d) => { if (!cancelled) trail = d; })
      .catch((e) => { if (!cancelled) error = e instanceof Error ? e.message : String(e); });
    return () => { cancelled = true; };
  });

  let index = $derived(trail ? Math.min(Math.max(step, 1), trail.steps.length) - 1 : 0);
  let current = $derived(trail ? trail.steps[index] : null);
  let firstSubject = $derived(trail?.subjects[0]);

  // The spaces every non-empty line of an excerpt starts with; the excerpt is shown without them.
  function commonIndent(code: string): number {
    let indent = Infinity;
    for (const line of code.split('\n')) {
      if (!line.trim()) continue;
      indent = Math.min(indent, line.length - line.replace(/^ +/, '').length);
    }
    return Number.isFinite(indent) ? indent : 0;
  }

  // The excerpt with the identifiers that open a symbol page, as in the file view.
  $effect(() => {
    const exc = current?.excerpt;
    const t = theme;
    codeLines = [];
    if (!exc) return;
    let cancelled = false;
    const indent = commonIndent(exc.code);
    const code = exc.code
      .split('\n')
      .map((line) => line.slice(Math.min(indent, line.length - line.trimStart().length)))
      .join('\n');
    loadFileDetail(exc.file)
      .then((file) => {
        const spans = codeSpans(file, exc.startLine, exc.endLine, indent);
        return highlightCppLines(code, t, spans, exc.startLine);
      })
      .catch(() => highlightCppLines(code, t, undefined, exc.startLine))
      .then((lines) => {
        if (!cancelled) codeLines = lines;
      });
    return () => {
      cancelled = true;
    };
  });

  function go(n: number) {
    if (!trail) return;
    const next = Math.min(Math.max(n, 1), trail.steps.length);
    navigate({ view: 'trail', slug, step: next });
  }

  function onKey(e: KeyboardEvent) {
    if (e.target instanceof Element && e.target.closest('[role="dialog"]')) return;
    const tag = (e.target as HTMLElement | null)?.tagName;
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
    if (e.key === 'ArrowRight') go(index + 2);
    else if (e.key === 'ArrowLeft') go(index);
  }

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<svelte:window onkeydown={onKey} />

<PageHeader heading={pageTitle}>
  <a href="#/atlas" class="crumb-icon"><Icon name="atlas" /> Systems</a>
  {#if firstSubject}
    <span class="sep">/</span>
    <a href={subjectHref(firstSubject.slug)} class="crumb-icon"><Icon name={firstSubject.icon} /> {firstSubject.title}</a>
  {/if}
  <span class="sep">/</span>
  <span class="crumb-icon current"><Icon name="trail" /> {trail?.title ?? slug}</span>
</PageHeader>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !trail || !current}
  <p class="muted">Loading trail…</p>
{:else}
  <section class="card hud head">
    <div class="card-body head-body">
      <span class="head-icon"><Icon name={trail.icon} size={48} /></span>
      <div class="head-text">
        <span class="eyebrow amber">Trail · {trail.steps.length} steps</span>
        <h1 bind:this={pageTitle} tabindex="-1" class="page-title">{trail.title}</h1>
        {#if trail.intro}<div class="intro prose">{@html atlasMarkdown(trail.intro)}</div>{/if}
        {#if trail.subjects.length > 0}
          <div class="subjects">
            {#each trail.subjects as sub}
              <a class="chip subject-chip" href={subjectHref(sub.slug)}><Icon name={sub.icon} size={14} />&nbsp;{sub.title}</a>
            {/each}
          </div>
        {/if}
      </div>
    </div>
  </section>

  <div class="trail-layout">
    <nav class="rail" aria-label="Steps of the trail">
      {#each trail.steps as s, i}
        <a href={trailHref(slug, i + 1)} class:active={i === index} class:done={i < index} aria-current={i === index ? 'step' : undefined}>
          <span class="rail-num">{i + 1}</span>
          <span class="rail-title">{@html atlasInline(s.title)}</span>
        </a>
      {/each}
    </nav>

    <article class="card step-card">
      <div class="card-body">
        <div class="step-head">
          <span class="eyebrow">Step {index + 1} of {trail.steps.length}</span>
          <div class="progress" aria-hidden="true">
            <span style="width: {((index + 1) / trail.steps.length) * 100}%"></span>
          </div>
        </div>
        <h2 class="step-title">{@html atlasInline(current.title)}</h2>
        <div class="step-text prose">{@html atlasMarkdown(current.text)}</div>

        {#if current.excerpt}
          {@const exc = current.excerpt}
          <div class="excerpt-box card">
            <div class="card-header">
              <span class="mono excerpt-title">
                {#if exc.symbolId}
                  <a href={symbolHref(exc.symbolId)}><strong>{exc.symbolName}</strong></a>
                {:else}
                  <strong>{exc.symbolName}</strong>
                {/if}
                <a class="badge badge-neutral mono" href={moduleHref(exc.module)}>{exc.module}</a>
                <span class="faint">{exc.file}:{exc.startLine}–{exc.endLine}</span>
              </span>
              <a class="btn" href={fileHref(exc.file, exc.startLine, exc.endLine, { trail: slug, step: index + 1 })}>Open in file →</a>
            </div>
            <div style="overflow-x: auto;">
              {#if codeLines.length > 0}
                <table class="code-table">
                  <tbody>
                    {#each codeLines as html, li}
                      <tr>
                        <td class="ln"><a href={fileHref(exc.file, exc.startLine + li, undefined, { trail: slug, step: index + 1 })}>{exc.startLine + li}</a></td>
                        <td class="code-line">{@html html || ' '}</td>
                      </tr>
                    {/each}
                  </tbody>
                </table>
              {:else}
                <pre class="mono excerpt-plain">{exc.code}</pre>
              {/if}
            </div>
          </div>
        {/if}

        <div class="step-nav">
          {#if index > 0}
            <a class="btn step-btn" href={trailHref(slug, index)}>
              ← <span class="step-btn-text"><span class="faint">Previous</span>{@html atlasInline(trail.steps[index - 1].title)}</span>
            </a>
          {:else}
            <span></span>
          {/if}
          {#if index < trail.steps.length - 1}
            <a class="btn step-btn next" href={trailHref(slug, index + 2)}>
              <span class="step-btn-text"><span class="faint">Next</span>{@html atlasInline(trail.steps[index + 1].title)}</span> →
            </a>
          {:else if firstSubject}
            <a class="btn step-btn next" href={subjectHref(firstSubject.slug)}>
              <span class="step-btn-text"><span class="faint">End of the trail</span>Back to {firstSubject.title}</span> →
            </a>
          {:else}
            <a class="btn step-btn next" href="#/atlas">
              <span class="step-btn-text"><span class="faint">End of the trail</span>All systems</span> →
            </a>
          {/if}
        </div>
      </div>
    </article>
  </div>
  <p class="source faint mono">Written in {trail.sourcePath} · ← and → keys move between steps</p>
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
  .head-text {
    min-width: 0;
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
  .subjects {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
    margin-top: 0.8rem;
  }
  .subject-chip {
    font-family: var(--font-body);
    font-size: var(--fs-sm);
  }
  .trail-layout {
    display: grid;
    grid-template-columns: 290px minmax(0, 1fr);
    gap: 1.5rem;
    align-items: start;
  }
  .rail {
    position: sticky;
    top: calc(var(--nav-height) + var(--title-height) + 16px);
    max-height: calc(100dvh - var(--nav-height) - var(--title-height) - 32px);
    overflow-y: auto;
    display: flex;
    flex-direction: column;
    border-left: 1px solid var(--border);
  }
  .rail a {
    display: grid;
    grid-template-columns: 1.8rem minmax(0, 1fr);
    gap: 0.4rem;
    align-items: baseline;
    padding: 0.45rem 0.6rem 0.45rem 0.9rem;
    margin-left: -1px;
    border-left: 2px solid transparent;
    color: var(--text-muted);
    font-size: var(--fs-sm);
    line-height: 1.35;
  }
  .rail a:hover {
    color: var(--text-heading);
    text-decoration: none;
    background: var(--bg-hover);
  }
  .rail a.done .rail-num {
    color: var(--accent);
  }
  .rail a.active {
    border-left-color: var(--accent);
    color: var(--text-heading);
    background: var(--accent-soft);
  }
  .rail-num {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-btn);
    color: var(--text-faint);
  }
  .rail a.active .rail-num {
    color: var(--amber);
  }
  .rail-title :global(code) {
    font-size: 0.92em;
  }
  @media (max-width: 1000px) {
    .trail-layout {
      grid-template-columns: minmax(0, 1fr);
    }
    .rail {
      position: static;
      max-height: none;
      flex-direction: row;
      flex-wrap: wrap;
      gap: 0.35rem;
      border-left: none;
    }
    .rail a {
      grid-template-columns: auto;
      min-width: 40px;
      min-height: 40px;
      margin: 0;
      padding: 0;
      justify-items: center;
      align-items: center;
      border: 1px solid var(--border-strong);
      background: var(--bg-muted);
    }
    .rail a.active {
      border-color: var(--accent);
    }
    .rail-title {
      display: none;
    }
  }
  .step-card > .card-body {
    padding: 1.5rem 1.75rem 1.75rem;
  }
  @media (max-width: 640px) {
    .step-card > .card-body {
      padding: 1.1rem 1rem 1.25rem;
    }
  }
  .step-head {
    display: flex;
    align-items: center;
    gap: 1rem;
  }
  .progress {
    flex: 1 1 auto;
    height: 2px;
    background: var(--border);
  }
  .progress span {
    display: block;
    height: 100%;
    background: var(--accent);
  }
  .step-title {
    margin: 0.6rem 0 0.5rem;
    font-size: var(--fs-guide-h2);
  }
  .step-text {
    max-width: 46em;
    font-size: var(--fs-prose);
    line-height: var(--lh-prose);
  }
  .step-text :global(p) {
    margin: 0.5rem 0;
  }
  .prose :global(code),
  .step-title :global(code),
  .rail-title :global(code),
  .step-btn-text :global(code) {
    font-family: var(--font-mono);
  }
  .prose :global(code) {
    padding: 0.06em 0.3em;
    background: var(--code-literal-bg);
    color: var(--code-literal);
    font-size: 0.84em;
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
  .step-title :global(code) {
    font-size: 0.85em;
  }
  .excerpt-box {
    margin: 1.25rem 0;
  }
  .excerpt-box .card-header {
    background: var(--bg-muted);
  }
  .excerpt-title {
    display: inline-flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem;
    min-width: 0;
    overflow-wrap: anywhere;
    font-size: var(--fs-xs);
  }
  .excerpt-plain {
    padding: 0.75rem 1rem;
    margin: 0;
    font-size: var(--fs-sm);
  }
  .step-nav {
    display: flex;
    justify-content: space-between;
    gap: 1rem;
    margin-top: 1.5rem;
  }
  .step-btn {
    min-height: 52px;
    padding: 0.4rem 1rem;
    max-width: 48%;
    text-align: left;
  }
  .step-btn.next {
    text-align: right;
    margin-left: auto;
  }
  .step-btn-text {
    display: flex;
    flex-direction: column;
    gap: 0.1rem;
    min-width: 0;
  }
  .step-btn-text :global(code) {
    font-size: 0.9em;
  }
  .step-btn-text .faint {
    font-size: var(--fs-label);
  }
  .source {
    margin: 1.25rem 0 0;
    font-size: var(--fs-xs);
  }
</style>
