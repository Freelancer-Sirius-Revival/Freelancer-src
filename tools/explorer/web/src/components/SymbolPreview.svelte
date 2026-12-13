<script lang="ts">
  import { onMount } from 'svelte';
  import PreviewContent from './PreviewContent.svelte';
  import type { Theme } from '../lib/theme';

  let { theme }: { theme: Theme } = $props();
  let anchor = $state<HTMLElement>();
  let panel = $state<HTMLElement>();
  let position = $state('');
  let timer: number;

  function dismiss() {
    clearTimeout(timer);
    anchor?.removeAttribute('aria-expanded');
    anchor = undefined;
  }

  function close() {
    if (panel?.contains(document.activeElement)) anchor?.focus({ preventScroll: true });
    dismiss();
  }

  function show(link: HTMLElement) {
    dismiss();
    if (!link.isConnected) return;
    const box = link.getBoundingClientRect();
    const above = box.top > innerHeight - box.bottom;
    const width = Math.min(680, document.documentElement.clientWidth - 20);
    const left = Math.max(10, Math.min(box.left - 24, document.documentElement.clientWidth - width - 10));
    const edge = above ? innerHeight - box.top : box.bottom;
    position = `width:${width}px; left:${left}px; ${above ? 'bottom' : 'top'}:${edge + 4}px; max-height:${innerHeight - edge - 14}px`;
    anchor = link;
    link.setAttribute('aria-expanded', 'true');
  }

  // Source links are HTML from the highlighter. Delegate once instead of attaching
  // individual handlers to thousands of identifiers in a large translation unit.
  function trigger(target: EventTarget | null) {
    return target instanceof Element ? target.closest<HTMLElement>('.code-sym-link') : null;
  }

  function inside(target: EventTarget | null) {
    return target instanceof Node && (panel?.contains(target) || anchor?.contains(target));
  }

  function hover(e: PointerEvent) {
    if (e.pointerType === 'touch' || e.buttons) return;
    clearTimeout(timer);
    if (inside(e.target) || panel?.contains(document.activeElement)) return;
    const link = trigger(e.target);
    if (link) timer = window.setTimeout(() => show(link), 250);
    else if (anchor && anchor !== document.activeElement) timer = window.setTimeout(dismiss, 180);
  }

  function focus(e: FocusEvent) {
    if (inside(e.target)) return;
    const link = trigger(e.target);
    if (link?.matches(':focus-visible')) show(link);
    else dismiss();
  }

  function key(e: KeyboardEvent) {
    if (e.key === 'Escape') close();
    if (anchor && (e.target === anchor || anchor.matches(':hover')) && e.key === 'F2') {
      e.preventDefault();
      panel?.focus({ preventScroll: true });
    }
  }

  onMount(() => {
    function scroll(e: Event) {
      if (!inside(e.target)) dismiss();
    }
    document.addEventListener('scroll', scroll, true);
    return () => {
      document.removeEventListener('scroll', scroll, true);
      dismiss();
    };
  });
</script>

<svelte:window
  onpointerover={hover}
  onpointerout={(e) => { if (!e.relatedTarget && !inside(document.activeElement)) dismiss(); }}
  onpointerdown={(e) => { if (!inside(e.target)) dismiss(); }}
  onfocusin={focus}
  onkeydown={key}
  onclick={(e) => {
    const link = trigger(e.target);
    if (link?.dataset.externalFile) show(link);
    else if (e.target instanceof Element && e.target.closest('a')) dismiss();
  }}
  onhashchange={dismiss}
  onresize={dismiss}
/>

{#if anchor}
  {#key anchor}
    <div bind:this={panel} class="preview" style={position} role="dialog" tabindex="-1"
      aria-label="Preview {anchor.dataset.symbol}">
      <button class="close" aria-label="Close preview" title="Close (Esc)" onclick={close}>×</button>
      <PreviewContent symbolId={anchor.dataset.symbol!} externalFile={anchor.dataset.externalFile} {theme} />
    </div>
  {/key}
{/if}

<style>
  .preview {
    position: fixed;
    display: flex;
    flex-direction: column;
    z-index: 100;
    overflow: auto;
    overscroll-behavior: contain;
    padding: .8rem 1rem;
    font-size: var(--fs-sm);
    overflow-wrap: anywhere;
    background: var(--bg-elev);
    border: 1px solid var(--border-strong);
    border-top: 2px solid var(--accent);
    box-shadow: var(--shadow-pop);
  }
  .close {
    position: absolute;
    top: .4rem;
    right: .5rem;
    border: 0;
    background: none;
    color: var(--text-muted);
    cursor: pointer;
    font-size: var(--fs-h2);
    line-height: 1.3;
    width: 2rem;
  }
  .close:hover { color: var(--text-heading); background: var(--bg-hover); }
</style>
