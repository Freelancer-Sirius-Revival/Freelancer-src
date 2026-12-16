<script lang="ts">
  import { tick, type Snippet } from 'svelte';
  import DiagramControls from './DiagramControls.svelte';

  let {
    size, startAtActualSize = false, children,
  }: {
    size: { width: number; height: number } | null;
    startAtActualSize?: boolean;
    children: Snippet<[number]>;
  } = $props();

  let frame = $state<HTMLDivElement>();
  let content: HTMLDivElement;
  let scale = $state(1);
  let fitScale = $state(1);
  let fitting = $state(true);

  $effect(() => {
    const dimensions = size;
    const canvas = frame;
    if (!dimensions || !canvas) return;
    fitting = !startAtActualSize;
    scale = 1;
    canvas.scrollTo(0, 0);
    const observer = new ResizeObserver(() => {
      if (!canvas.offsetWidth) return;
      const style = getComputedStyle(canvas);
      // Use the full frame width, including any scrollbar that disappears on fit.
      const width = canvas.offsetWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight);
      const height = parseFloat(style.maxHeight) - parseFloat(style.paddingTop) - parseFloat(style.paddingBottom);
      fitScale = Math.min(1, width / dimensions.width, height / dimensions.height);
      if (fitting) scale = fitScale;
    });
    observer.observe(canvas);
    return () => observer.disconnect();
  });

  async function zoom(value?: number, pointer?: WheelEvent) {
    if (!frame) return;
    fitting = value === undefined;
    if (value === undefined) {
      scale = fitScale;
      frame.scrollTo(0, 0);
      return;
    }

    // Keep the same point under the cursor (or the centre for toolbar clicks).
    const bounds = frame.getBoundingClientRect();
    const clientX = pointer?.clientX ?? bounds.left + frame.clientWidth / 2;
    const clientY = pointer?.clientY ?? bounds.top + frame.clientHeight / 2;
    const previous = content.getBoundingClientRect();
    const x = (clientX - previous.left) / scale;
    const y = (clientY - previous.top) / scale;
    scale = value;
    await tick();
    const next = content.getBoundingClientRect();
    frame.scrollLeft += next.left + x * scale - clientX;
    frame.scrollTop += next.top + y * scale - clientY;
  }

  function panBy(dx: number, dy: number) {
    if (!frame) return;
    frame.scrollLeft -= dx;
    frame.scrollTop -= dy;
  }
</script>

{#if size}
  <DiagramControls {frame} {scale} {fitScale} {fitting} {zoom} {panBy} />
{/if}
<div class="viewport" bind:this={frame}>
  <div
    class="content"
    bind:this={content}
    style:width={size ? size.width * scale + 'px' : undefined}
    style:height={size ? size.height * scale + 'px' : undefined}
  >
    {@render children(scale)}
  </div>
</div>

<style>
  .viewport {
    padding: 1rem;
    box-sizing: border-box;
    max-height: 72vh;
    overflow: auto;
    background: var(--graph-bg);
  }
  .content {
    margin: 0 auto;
    overflow: clip;
  }
</style>
