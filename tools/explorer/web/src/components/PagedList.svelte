<script lang="ts" generics="T">
  import type { Snippet } from 'svelte';

  let { items, label, filter = '', size = 50, children }: {
    items: T[];
    label: string;
    filter?: string;
    size?: number;
    children: Snippet<[T[]]>;
  } = $props();

  let page = $state(0);
  let pages = $derived(Math.ceil(items.length / size));
  let start = $derived(page * size);
  let top: HTMLElement;

  // The scroll position saved by scroll-memory belongs to this page of results.
  $effect(() => {
    const count = pages;
    const key = filter;
    const saved = history.state?.list;
    page = saved?.label === label && saved.filter === key && saved.page < count ? saved.page : 0;
  });

  function changePage(next: number, bottom: boolean) {
    page = next;
    history.replaceState({ ...history.state, list: { label, filter, page } }, '');
    if (bottom) top.scrollIntoView();
  }
</script>

{#snippet controls(bottom: boolean)}
  <nav aria-label={label + ' pages'}>
    <span class="muted" aria-live="polite">{start + 1}&ndash;{Math.min(start + size, items.length)} of {items.length.toLocaleString()}</span>
    <button class="btn" disabled={!page} onclick={() => changePage(page - 1, bottom)}>Previous</button>
    <select class="input" aria-label={label + ' page'} value={page}
      onchange={(e) => changePage(Number(e.currentTarget.value), bottom)}>
      {#each Array(pages) as _, i}
        <option value={i}>Page {i + 1}</option>
      {/each}
    </select>
    <button class="btn" disabled={page >= pages - 1} onclick={() => changePage(page + 1, bottom)}>Next</button>
  </nav>
{/snippet}

<div bind:this={top}>
  {#if !items.length}
    <p class="muted">No matching {label}.</p>
  {:else}
    {#if pages > 1}{@render controls(false)}{/if}
    {@render children(items.slice(start, start + size))}
    {#if pages > 1}{@render controls(true)}{/if}
  {/if}
</div>

<style>
  div { scroll-margin-top: calc(var(--nav-height) + var(--title-height, 0px) + 10px); }
  nav { display: flex; flex-wrap: wrap; align-items: center; gap: .45rem; padding: .6rem 1rem; }
  span { margin-right: auto; font-size: var(--fs-sm); }
  p { padding: .8rem 1rem; margin: 0; }
</style>
