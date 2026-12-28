<script lang="ts">
  import Icon from './Icon.svelte';

  let { tiles }: { tiles: { href: string; icon: string; title: string; summary: string }[] } = $props();
</script>

<div class="tile-grid">
  {#each tiles as tile}
    <a class="card tile" href={tile.href}>
      <span class="tile-icon"><Icon name={tile.icon} size={44} /></span>
      <span class="tile-text">
        <span class="tile-title">{tile.title}</span>
        <span class="tile-summary">{tile.summary}</span>
      </span>
    </a>
  {/each}
</div>

<style>
  .tile-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, 300px), 1fr));
    gap: 1rem;
    margin-top: 0.9rem;
  }
  .tile {
    display: flex;
    gap: 1rem;
    align-items: flex-start;
    padding: 1.1rem 1.2rem;
    color: var(--text);
    transition: border-color 0.15s ease;
  }
  .tile:hover {
    text-decoration: none;
    color: var(--text);
    border-color: var(--accent);
  }
  .tile-icon {
    display: inline-flex;
    padding: 6px;
    color: var(--accent);
    border: 1px solid var(--border-strong);
    background: var(--bg-muted);
    --icon-stroke: 1.6px;
  }
  .tile:hover .tile-icon {
    border-color: var(--accent);
  }
  .tile-text {
    display: flex;
    flex-direction: column;
    gap: 0.3rem;
    min-width: 0;
  }
  .tile-title {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-h3);
    color: var(--text-heading);
    line-height: var(--lh-heading);
  }
  .tile:hover .tile-title {
    color: var(--accent-strong);
  }
  .tile-summary {
    color: var(--text-lead);
    font-size: var(--fs-sm);
  }
</style>
