<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import type { GuideMermaidAnchor } from '../lib/types';
  import { themeVar, type Theme } from '../lib/theme';
  import { fileHref, symbolHref } from '../lib/router';
  import { attachMiddleButtonPan } from '../lib/graph-pan';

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
  let scale = $state(1);
  let fitScale = 1;
  let fitting = $state(true);
  let anchorCount = $derived(Object.keys(anchors).length);

  function measure(requested?: number, pointer?: WheelEvent) {
    const frame = containerEl;
    const svg = frame?.querySelector('svg');
    if (!frame || !svg) return;
    const { width, height } = svg.viewBox.baseVal;
    if (!width || !height || !frame.clientWidth) return;

    const style = getComputedStyle(frame);
    const availableWidth = frame.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight);
    const availableHeight = parseFloat(style.maxHeight) - parseFloat(style.paddingTop) - parseFloat(style.paddingBottom);
    fitScale = Math.min(1, availableWidth / width, availableHeight / height);
    const previous = svg.getBoundingClientRect();
    const bounds = frame.getBoundingClientRect();
    const clientX = pointer?.clientX ?? bounds.left + frame.clientWidth / 2;
    const clientY = pointer?.clientY ?? bounds.top + frame.clientHeight / 2;
    const x = (clientX - previous.left) / previous.width;
    const y = (clientY - previous.top) / previous.height;

    scale = fitting ? fitScale : Math.min(5, Math.max(Math.min(fitScale, 0.1), requested ?? scale));
    svg.style.maxWidth = 'none';
    svg.style.width = width * scale + 'px';
    svg.style.height = height * scale + 'px';
    if (fitting) {
      frame.scrollTo(0, 0);
    } else if (requested !== undefined) {
      // Auto margins centre small diagrams, so measure the new origin after scaling.
      const next = svg.getBoundingClientRect();
      frame.scrollLeft += next.left + x * next.width - clientX;
      frame.scrollTop += next.top + y * next.height - clientY;
    }
  }

  function zoom(value?: number, pointer?: WheelEvent) {
    fitting = value === undefined;
    measure(value, pointer);
  }

  function onWheel(event: WheelEvent) {
    if (!event.deltaY || event.shiftKey || !containerEl?.querySelector('svg')) return;
    // Leave downward page scrolling alone when the whole diagram already fits.
    if (fitting && event.deltaY > 0 && !event.ctrlKey) return;
    event.preventDefault();
    const pixels = event.deltaY * (event.deltaMode === 0 ? 1 : event.deltaMode === 1 ? 16 : containerEl.clientHeight);
    const factor = Math.exp(Math.max(-0.4, Math.min(0.4, -pixels * 0.002)));
    const next = scale * factor;
    zoom(next <= fitScale ? undefined : next, event);
  }

  async function renderDiagram() {
    if (!containerEl) return;
    const id = ++seq;
    errorMsg = null;
    fitting = true;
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
        for (const [nodeId, anchor] of Object.entries(anchors)) {
          const href = anchor.kind === 'symbol' ? symbolHref(anchor.target) : fileHref(anchor.target);
          // Mermaid flowchart nodes have id like "flowchart-<nodeId>-<num>" or data-id="<nodeId>"
          const candidates = svgEl.querySelectorAll(
            `g.node[id^="flowchart-${CSS.escape(nodeId)}-"], g.node[data-id="${CSS.escape(nodeId)}"], g[id="${CSS.escape(nodeId)}"]`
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
      measure();
    } catch (err) {
      if (id !== seq) return;
      containerEl.replaceChildren();
      errorMsg = err instanceof Error ? err.message : String(err);
    }
  }

  let resizeObserver: ResizeObserver | null = null;
  let detachMiddleButtonPan: (() => void) | null = null;

  onMount(() => {
    if (!containerEl) return;
    const canvas = containerEl;
    canvas.addEventListener('wheel', onWheel, { passive: false });
    resizeObserver = new ResizeObserver(() => measure());
    resizeObserver.observe(canvas);
    detachMiddleButtonPan = attachMiddleButtonPan(canvas, (dx, dy) => {
      canvas.scrollLeft -= dx;
      canvas.scrollTop -= dy;
    });
    return () => canvas.removeEventListener('wheel', onWheel);
  });

  onDestroy(() => {
    seq++;
    resizeObserver?.disconnect();
    resizeObserver = null;
    detachMiddleButtonPan?.();
    detachMiddleButtonPan = null;
  });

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
  {#if !errorMsg}
    <div class="mmd-bar">
      <span>Wheel to zoom · Middle-drag to pan</span>
      <button class="btn mmd-fit" aria-label="Zoom out" onclick={() => zoom(scale / 1.25)}>&minus;</button>
      <span aria-live="polite">{Math.round(scale * 100)}%</span>
      <button class="btn mmd-fit" aria-label="Zoom in" disabled={scale >= 5} onclick={() => zoom(scale * 1.25)}>+</button>
      <button class="btn mmd-fit" aria-pressed={fitting} onclick={() => zoom()}>Fit</button>
      <button class="btn mmd-fit" onclick={() => zoom(1)}>Actual size</button>
    </div>
  {/if}
  <div class="mmd-canvas" bind:this={containerEl}></div>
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
  .mmd-bar {
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    justify-content: center;
    gap: 0.75rem;
    padding: 0.35rem 0.5rem 0.35rem 1rem;
    border-bottom: 1px solid var(--border-soft);
    font-size: var(--fs-xs);
    color: var(--text-muted);
  }
  .mmd-fit {
    min-height: 28px;
    padding: 0 0.6rem;
    font-size: var(--fs-xs);
  }
  .mmd-canvas {
    padding: 1rem;
    box-sizing: border-box;
    max-height: 72vh;
    overflow: auto;
    background: var(--graph-bg);
  }
  .mmd-canvas :global(svg) {
    display: block;
    margin: 0 auto;
    max-width: none;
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
