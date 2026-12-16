<script lang="ts">
  import { guidesHref } from '../lib/router';

  let { tags, selected }: { tags: string[]; selected?: string } = $props();
</script>

<div class="tags">
  {#each tags as tag}
    <a href={guidesHref(tag)} class:active={tag === selected}
      aria-label="Browse guides tagged {tag}">{tag}</a>
  {/each}
</div>

<style>
  .tags { display: flex; flex-wrap: wrap; gap: .4rem; }
  a {
    display: inline-flex;
    align-items: center;
    padding: .25rem .55rem;
    border: 1px solid var(--border-soft);
    border-radius: var(--radius);
    background: var(--bg-muted);
    font-size: var(--fs-sm);
    line-height: 1.3;
    text-decoration: none;
  }
  a.active, a:hover, a:focus-visible {
    color: var(--accent-strong);
    border-color: var(--accent);
    background: var(--accent-soft);
  }
</style>
