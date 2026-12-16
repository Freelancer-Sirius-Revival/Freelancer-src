<script lang="ts">
  import type { Snippet } from 'svelte';

  let {
    heading, children, actions, onback, maxWidth, header = $bindable(),
  }: {
    heading: HTMLHeadingElement | undefined;
    children: Snippet;
    actions?: Snippet;
    onback?: () => void;
    maxWidth?: string;
    header?: HTMLElement;
  } = $props();

  let height = $state(44);
  let showBackToTop = $state(false);

  // Keep the outline and page jumps clear of the title, even when it wraps.
  $effect(() => {
    const main = header?.closest('main');
    if (!main) return;
    main.style.setProperty('--title-height', height + 'px');
    return () => { main.style.removeProperty('--title-height'); };
  });

  $effect(() => {
    const title = heading;
    const bar = header;
    if (!title || !bar) {
      showBackToTop = false;
      return;
    }
    const update = () => {
      showBackToTop = title.getBoundingClientRect().bottom <= bar.getBoundingClientRect().bottom;
    };
    update();
    window.addEventListener('scroll', update, { passive: true });
    window.addEventListener('resize', update);
    return () => {
      window.removeEventListener('scroll', update);
      window.removeEventListener('resize', update);
    };
  });

  function backToTop() {
    onback?.();
    heading?.focus({ preventScroll: true });
    const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    window.scrollTo({ top: 0, behavior: reducedMotion ? 'instant' : 'smooth' });
  }
</script>

<header class="page-header" bind:this={header} bind:offsetHeight={height} style:max-width={maxWidth}>
  <div class="breadcrumbs">
    {@render children()}
  </div>
  {@render actions?.()}
  <button type="button" class="btn back-to-top" class:visible={showBackToTop}
    aria-label="Back to top" title="Back to top" onclick={backToTop}>
    <svg viewBox="0 0 20 20" width="18" height="18" fill="none" stroke="currentColor"
      stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <path d="M4 3h12M10 17V7m-5 5 5-5 5 5"/>
    </svg>
    <span>Back to top</span>
  </button>
</header>

<style>
  .page-header {
    position: sticky;
    top: var(--nav-height);
    z-index: 10;
    display: flex;
    align-items: center;
    gap: .75rem;
    min-height: 44px;
    margin: 0 auto 1rem;
    background: var(--bg);
    border-bottom: 1px solid var(--border);
  }
  .breadcrumbs {
    flex-wrap: nowrap;
    min-width: 0;
    margin: 0 auto 0 0;
    padding: .5rem 0;
    overflow-wrap: anywhere;
  }
  .breadcrumbs > :global(:last-child) {
    color: var(--text-heading);
    font-weight: 600;
    line-height: 1.3;
  }
  .breadcrumbs > :global(:last-child:not(.mono)) {
    font-size: var(--fs-body);
  }
  /* Reserve the space so showing the button never reflows a wrapped title. */
  .back-to-top {
    visibility: hidden;
    flex-shrink: 0;
    color: var(--accent-text);
    font-size: var(--fs-sm);
  }
  .back-to-top.visible { visibility: visible; }
  @media (max-width: 1099px) {
    .back-to-top { width: 40px; min-height: 40px; padding: 0; }
    .back-to-top span { display: none; }
  }
  @media (max-width: 680px) {
    .breadcrumbs > :global(:last-child:not(.mono)) { font-size: var(--fs-sm); }
    .breadcrumbs > :global(:nth-last-child(n+4)) { display: none; }
  }
</style>
