<script lang="ts">
  import { onDestroy } from 'svelte';
  import type { GuideMermaidAnchor } from '../lib/types';
  import { themeVar, type Theme } from '../lib/theme';
  import { fileHref, symbolHref } from '../lib/router';
  import DiagramViewport from './DiagramViewport.svelte';

  let {
    code,
    anchors,
    theme,
  }: {
    code: string;
    anchors: Record<string, GuideMermaidAnchor>;
    theme: Theme;
  } = $props();

  let containerEl: HTMLDivElement | undefined = $state();
  let errorMsg = $state<string | null>(null);
  let seq = 0;
  let size = $state<{ width: number; height: number } | null>(null);
  let anchorCount = $derived(Object.keys(anchors).length);

  async function renderDiagram() {
    if (!containerEl) return;
    const id = ++seq;
    errorMsg = null;
    size = null;
    try {
      const { default: mermaid } = await import('mermaid');
      // Colours come from the theme variables (hex values, which Mermaid needs to derive shades).
      const c = (name: string, fallback: string) => themeVar(name, fallback);
      mermaid.initialize({
        startOnLoad: false,
        suppressErrorRendering: true,
        sequence: { wrap: true, diagramMarginX: 24, diagramMarginY: 20 },
        securityLevel: 'loose',
        theme: 'base',
        darkMode: theme === 'dark',
        fontFamily: themeVar('--font-mono', 'monospace'),
        themeVariables: {
          darkMode: theme === 'dark',
          background: c('--graph-bg', '#070d18'),
          fontFamily: themeVar('--font-mono', 'monospace'),
          fontSize: themeVar('--fs-body', '14px'),
          primaryColor: c('--graph-node', '#0d1626'),
          primaryBorderColor: c('--graph-dll', '#5cc8ff'),
          primaryTextColor: c('--graph-node-text', '#dbe7f5'),
          secondaryColor: c('--graph-exe-bg', '#2a2214'),
          secondaryBorderColor: c('--graph-exe', '#ffb347'),
          secondaryTextColor: c('--graph-node-text', '#dbe7f5'),
          tertiaryColor: c('--graph-group-bg', '#0a1322'),
          tertiaryBorderColor: c('--graph-group-border', '#1d3350'),
          tertiaryTextColor: c('--graph-node-text', '#dbe7f5'),
          mainBkg: c('--graph-node', '#0d1626'),
          nodeBorder: c('--graph-dll', '#5cc8ff'),
          clusterBkg: c('--graph-group-bg', '#0a1322'),
          clusterBorder: c('--graph-group-border', '#1d3350'),
          titleColor: c('--graph-node-text', '#dbe7f5'),
          lineColor: c('--graph-edge-runtime', '#2b8fd0'),
          textColor: c('--graph-node-text', '#dbe7f5'),
          edgeLabelBackground: c('--graph-bg', '#070d18'),
          noteBkgColor: c('--graph-exe-bg', '#2a2214'),
          noteBorderColor: c('--graph-exe', '#ffb347'),
          noteTextColor: c('--graph-node-text', '#dbe7f5'),
          actorBkg: c('--graph-node', '#0d1626'),
          actorBorder: c('--graph-dll', '#5cc8ff'),
          actorTextColor: c('--graph-node-text', '#dbe7f5'),
          actorLineColor: c('--graph-edge', '#3a5577'),
          signalColor: c('--graph-node-text', '#dbe7f5'),
          signalTextColor: c('--graph-node-text', '#dbe7f5'),
          labelBoxBkgColor: c('--graph-node', '#0d1626'),
          labelBoxBorderColor: c('--graph-dll', '#5cc8ff'),
          labelTextColor: c('--graph-node-text', '#dbe7f5'),
          loopTextColor: c('--graph-node-text', '#dbe7f5'),
          activationBkgColor: c('--graph-current-bg', '#123a55'),
          activationBorderColor: c('--graph-dll', '#5cc8ff'),
          sequenceNumberColor: c('--graph-bg', '#070d18'),
        },
      });
      await document.fonts.ready;
      if (id !== seq) return;
      const renderId = `mmd-${seq}-${Math.random().toString(36).slice(2, 7)}`;
      const { svg } = await mermaid.render(renderId, code);
      if (id !== seq) return;
      containerEl.innerHTML = svg;

      // Bind clickable links onto anchored Mermaid nodes
      const svgEl = containerEl.querySelector('svg');
      if (svgEl) {
        // Include labels and arrowheads that extend past Mermaid's nominal bounds.
        const content = svgEl.getBBox();
        const box = svgEl.viewBox.baseVal;
        const left = Math.min(box.x, content.x - 12);
        const top = Math.min(box.y, content.y - 12);
        const right = Math.max(box.x + box.width, content.x + content.width + 12);
        const bottom = Math.max(box.y + box.height, content.y + content.height + 12);
        svgEl.setAttribute('viewBox', `${left} ${top} ${right - left} ${bottom - top}`);
        size = { width: right - left, height: bottom - top };
        svgEl.style.maxWidth = 'none';
        svgEl.style.width = '100%';
        svgEl.style.height = '100%';
        for (const [nodeId, anchor] of Object.entries(anchors)) {
          const href = anchor.kind === 'symbol' ? symbolHref(anchor.target) : fileHref(anchor.target);
          // Mermaid can prefix flowchart IDs with this diagram's render ID.
          const id = CSS.escape(nodeId);
          const candidates = svgEl.querySelectorAll(
            `g.node[id^="${renderId}-flowchart-${id}-"], g.node[id^="flowchart-${id}-"], ` +
            `g.node[data-id="${id}"], g[id="${id}"]`
          );
          candidates.forEach((el) => {
            const g = el as SVGGElement;
            g.style.cursor = 'pointer';
            g.classList.add('mmd-anchored-node');
            const titleEl = document.createElementNS('http://www.w3.org/2000/svg', 'title');
            titleEl.textContent = `${anchor.name} (${anchor.module || anchor.kind}) — click to open`;
            g.appendChild(titleEl);
            g.addEventListener('click', (e) => {
              e.preventDefault();
              window.location.hash = href;
            });
          });
        }
      }
    } catch (err) {
      if (id !== seq) return;
      containerEl.replaceChildren();
      errorMsg = err instanceof Error ? err.message : String(err);
    }
  }

  onDestroy(() => { seq++; });

  $effect(() => {
    void code;
    void anchors;
    void theme;
    renderDiagram();
  });
</script>

<div class="mmd-card card">
  {#if errorMsg}
    <div class="notice-banner">Diagram render error: {errorMsg}</div>
  {/if}
  <DiagramViewport {size}>
    <div class="mmd-canvas" bind:this={containerEl}></div>
  </DiagramViewport>
  {#if anchorCount > 0}
    <details class="mmd-anchors">
      <summary>Linked nodes ({anchorCount})</summary>
      <div class="mmd-anchor-list">
        {#each Object.entries(anchors) as [, anc]}
          <a href={anc.kind === 'symbol' ? symbolHref(anc.target) : fileHref(anc.target)}>{anc.name}</a>
        {/each}
      </div>
    </details>
  {/if}
</div>

<style>
  .mmd-card {
    margin: 1.25rem 0;
  }
  .mmd-canvas {
    height: 100%;
  }
  .mmd-canvas :global(svg) {
    display: block;
  }
  .mmd-canvas :global(.mmd-anchored-node:hover rect),
  .mmd-canvas :global(.mmd-anchored-node:hover polygon) {
    stroke: var(--amber) !important;
    stroke-width: 2.5px !important;
  }
  .mmd-anchors {
    padding: 0.4rem 1rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-xs);
  }
  .mmd-anchors summary {
    color: var(--text-muted);
    font-family: var(--font-body);
    font-weight: 600;
    letter-spacing: var(--ls-label);
  }
  .mmd-anchor-list {
    display: flex;
    flex-wrap: wrap;
    gap: 0.2rem 1rem;
    padding: 0.4rem 0 0.2rem;
    font-family: var(--font-mono);
  }
</style>
