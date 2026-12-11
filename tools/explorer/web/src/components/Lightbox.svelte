<script lang="ts" module>
  export interface LightboxItem {
    src: string;
    alt: string;
    caption?: string;
  }
</script>

<script lang="ts">
  import { onMount, tick } from 'svelte';

  // The enlarged view of a guide's pictures: fitted to the window, or at actual size with the
  // picture dragged to pan; the arrow keys step through the pictures of the guide.
  let {
    items,
    index = $bindable(),
    onClose,
  }: {
    items: LightboxItem[];
    index: number;
    onClose: () => void;
  } = $props();

  let item = $derived(items[index]);
  let actualSize = $state(false);
  // Whether the picture is larger than the window, so that actual size shows more.
  let canZoom = $state(false);
  let dialogEl: HTMLElement | undefined = $state();
  let stageEl: HTMLElement | undefined = $state();
  let imgEl: HTMLImageElement | undefined = $state();
  let drag: { x: number; y: number; left: number; top: number; moved: boolean } | null = null;

  function measure() {
    if (!imgEl || !stageEl) return;
    canZoom = imgEl.naturalWidth > stageEl.clientWidth + 1 || imgEl.naturalHeight > stageEl.clientHeight + 1;
  }

  // A picture already in the cache is complete before its load event could be seen.
  $effect(() => {
    if (imgEl?.complete) measure();
  });

  function step(delta: number) {
    if (items.length < 2) return;
    index = (index + delta + items.length) % items.length;
    actualSize = false;
    canZoom = false;
  }

  /** Switches between fitted and actual size; zooming in keeps the point at (fx, fy) centred. */
  async function toggleSize(fx = 0.5, fy = 0.5) {
    if (!actualSize && !canZoom) return;
    actualSize = !actualSize;
    await tick();
    if (!actualSize || !stageEl || !imgEl) return;
    stageEl.scrollLeft = fx * imgEl.naturalWidth - stageEl.clientWidth / 2;
    stageEl.scrollTop = fy * imgEl.naturalHeight - stageEl.clientHeight / 2;
  }

  function onPointerDown(e: PointerEvent) {
    if (e.button !== 0 || !stageEl) return;
    drag = { x: e.clientX, y: e.clientY, left: stageEl.scrollLeft, top: stageEl.scrollTop, moved: false };
    stageEl.setPointerCapture(e.pointerId);
  }

  function onPointerMove(e: PointerEvent) {
    if (!drag || !stageEl) return;
    const dx = e.clientX - drag.x;
    const dy = e.clientY - drag.y;
    if (Math.abs(dx) + Math.abs(dy) > 4) drag.moved = true;
    if (actualSize) {
      stageEl.scrollLeft = drag.left - dx;
      stageEl.scrollTop = drag.top - dy;
    }
  }

  function onPointerUp(e: PointerEvent) {
    const started = drag;
    drag = null;
    if (!started || started.moved || !imgEl) return;
    const rect = imgEl.getBoundingClientRect();
    const onPicture = e.clientX >= rect.left && e.clientX <= rect.right && e.clientY >= rect.top && e.clientY <= rect.bottom;
    if (!onPicture) {
      // A click beside the fitted picture closes the view.
      if (!actualSize) onClose();
      return;
    }
    toggleSize((e.clientX - rect.left) / rect.width, (e.clientY - rect.top) / rect.height);
  }

  function onKeydown(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.preventDefault();
      onClose();
    } else if (e.key === 'ArrowLeft') {
      e.preventDefault();
      step(-1);
    } else if (e.key === 'ArrowRight') {
      e.preventDefault();
      step(1);
    } else if (e.key === 'z' || e.key === 'Z') {
      e.preventDefault();
      toggleSize();
    } else if (e.key === 'Tab' && dialogEl) {
      // Focus stays inside the view while it is open.
      const focusable = [...dialogEl.querySelectorAll<HTMLElement>('button:not([disabled])')];
      if (focusable.length === 0) return;
      const first = focusable[0];
      const last = focusable[focusable.length - 1];
      if (e.shiftKey && document.activeElement === first) {
        e.preventDefault();
        last.focus();
      } else if (!e.shiftKey && document.activeElement === last) {
        e.preventDefault();
        first.focus();
      }
    }
  }

  onMount(() => {
    const opener = document.activeElement as HTMLElement | null;
    const root = document.documentElement;
    const overflow = root.style.overflow;
    root.style.overflow = 'hidden';
    dialogEl?.querySelector<HTMLElement>('.lb-close')?.focus();
    return () => {
      root.style.overflow = overflow;
      opener?.focus?.({ preventScroll: true });
    };
  });
</script>

<svelte:window onresize={measure} />

<div
  class="lb"
  role="dialog"
  aria-modal="true"
  aria-label={item.alt}
  tabindex="-1"
  bind:this={dialogEl}
  onkeydown={onKeydown}
>
  <div class="lb-bar">
    {#if items.length > 1}
      <span class="lb-count">{index + 1} of {items.length}</span>
    {/if}
    <div class="lb-tools">
      {#if items.length > 1}
        <button type="button" class="btn lb-btn" onclick={() => step(-1)} title="Previous picture (←)">← Previous</button>
        <button type="button" class="btn lb-btn" onclick={() => step(1)} title="Next picture (→)">Next →</button>
      {/if}
      <button
        type="button"
        class="btn lb-btn"
        onclick={() => toggleSize()}
        disabled={!canZoom && !actualSize}
        title="Fitted or actual size (Z, or click the picture)"
      >
        {actualSize ? 'Fit to window' : 'Actual size'}
      </button>
      <button type="button" class="btn lb-btn lb-close" onclick={onClose} title="Close (Esc)">✕ Close</button>
    </div>
  </div>

  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div
    class="lb-stage"
    class:actual={actualSize}
    class:zoomable={canZoom}
    bind:this={stageEl}
    onpointerdown={onPointerDown}
    onpointermove={onPointerMove}
    onpointerup={onPointerUp}
    onpointercancel={() => { drag = null; }}
  >
    {#key item.src}
      <img
        bind:this={imgEl}
        src={item.src}
        alt={item.alt}
        draggable="false"
        onload={measure}
      />
    {/key}
  </div>

  {#if item.caption}
    <div class="lb-caption">{item.caption}</div>
  {/if}
</div>

<style>
  .lb {
    position: fixed;
    inset: 0;
    z-index: 200;
    display: flex;
    flex-direction: column;
    background: rgba(3, 7, 14, 0.97);
    color: #f1f5f9;
    outline: none;
  }
  .lb-bar {
    display: flex;
    align-items: center;
    gap: 1rem;
    padding: 0.6rem 1rem;
  }
  .lb-count {
    font-size: var(--fs-sm);
    color: #b8c9de;
    font-variant-numeric: tabular-nums;
  }
  .lb-tools {
    display: flex;
    flex-wrap: wrap;
    gap: 0.5rem;
    margin-left: auto;
  }
  .lb-btn {
    min-height: 40px;
    background: #0d1626;
    border-color: #2a4568;
    color: #dbe7f5;
  }
  .lb-btn:hover {
    border-color: #5cc8ff;
    color: #ffffff;
  }
  .lb-btn:disabled {
    opacity: 0.45;
    cursor: default;
  }
  .lb-stage {
    flex: 1 1 auto;
    min-height: 0;
    display: flex;
    overflow: hidden;
    padding: 0 1rem;
    touch-action: none;
  }
  .lb-stage img {
    margin: auto;
    max-width: 100%;
    max-height: 100%;
    object-fit: contain;
    user-select: none;
    box-shadow: 0 12px 36px rgba(0, 0, 0, 0.5);
  }
  .lb-stage.zoomable img {
    cursor: zoom-in;
  }
  .lb-stage.actual {
    overflow: auto;
    cursor: grab;
  }
  .lb-stage.actual img {
    max-width: none;
    max-height: none;
    cursor: grab;
  }
  .lb-caption {
    max-width: 960px;
    margin: 0 auto;
    padding: 0.7rem 1rem 1rem;
    font-size: var(--fs-body);
    line-height: var(--lh-ui);
    text-align: center;
  }
</style>
