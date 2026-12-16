<script lang="ts">
  import { attachMiddleButtonPan } from '../lib/graph-pan';

  let {
    frame, scale, fitScale, fitting, zoom, panBy,
  }: {
    frame: HTMLDivElement | undefined;
    scale: number;
    fitScale: number;
    fitting: boolean;
    zoom: (value?: number, pointer?: WheelEvent) => void;
    panBy: (dx: number, dy: number) => void;
  } = $props();

  const maxScale = 5;
  let minScale = $derived(Math.min(fitScale, 0.1));

  function zoomBy(factor: number, pointer?: WheelEvent) {
    const next = Math.min(maxScale, Math.max(minScale, scale * factor));
    if (pointer && scale > fitScale && next <= fitScale) zoom();
    else zoom(next, pointer);
  }

  function onWheel(event: WheelEvent) {
    if (!frame || !event.deltaY || event.shiftKey) return;
    // Let the page scroll once the whole diagram is visible.
    if (event.deltaY > 0 && scale <= fitScale && !event.ctrlKey) return;
    event.preventDefault();
    const pixels = event.deltaY * (event.deltaMode === 0 ? 1 : event.deltaMode === 1 ? 16 : frame.clientHeight);
    zoomBy(Math.exp(Math.max(-0.4, Math.min(0.4, -pixels * 0.002))), event);
  }

  $effect(() => {
    const target = frame;
    if (!target) return;
    target.addEventListener('wheel', onWheel, { passive: false });
    const detachPan = attachMiddleButtonPan(target, panBy);
    return () => {
      target.removeEventListener('wheel', onWheel);
      detachPan();
    };
  });
</script>

<div class="diagram-controls">
  <span class="hint">Wheel to zoom · Middle-drag to pan</span>
  <button class="btn" aria-label="Zoom out" disabled={scale <= minScale} onclick={() => zoomBy(1 / 1.25)}>&minus;</button>
  <span class="level" aria-live="polite">{Math.round(scale * 100)}%</span>
  <button class="btn" aria-label="Zoom in" disabled={scale >= maxScale} onclick={() => zoomBy(1.25)}>+</button>
  <button class="btn" aria-pressed={fitting} onclick={() => zoom()}>Fit</button>
  <button class="btn" onclick={() => zoom(1)}>Actual size</button>
</div>

<style>
  .diagram-controls {
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    justify-content: center;
    gap: 0.4rem;
    padding: 0.35rem;
    border-bottom: 1px solid var(--border-soft);
    font-size: var(--fs-xs);
    color: var(--text-muted);
  }
  .hint {
    margin-right: 0.5rem;
  }
  .level {
    min-width: 4ch;
    text-align: center;
    font-variant-numeric: tabular-nums;
  }
  .btn {
    min-height: 28px;
    min-width: 28px;
    padding: 0 0.6rem;
    font-size: var(--fs-xs);
  }
  @media (max-width: 640px) {
    .hint {
      display: none;
    }
  }
</style>
