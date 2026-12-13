<script lang="ts">
  import { loadFileDetail } from '../lib/data';
  import { fileHref } from '../lib/router';
  import type { UsedByEntry } from '../lib/types';

  let { entry }: { entry: UsedByEntry } = $props();
  let selected = $state(0);
  let line = $derived(entry.lines[selected]);
  let start = $derived(Math.max(1, line - 2));
</script>

<div class="bar">
  <button class="btn" disabled={!selected} onclick={() => selected--}>Previous</button>
  <select class="input mono" aria-label="Reference line" bind:value={selected}>
    {#each entry.lines as ln, i}
      <option value={i}>Line {ln}</option>
    {/each}
  </select>
  <button class="btn" disabled={selected + 1 >= entry.lines.length} onclick={() => selected++}>Next</button>
  <span class="muted">{selected + 1} of {entry.lines.length}</span>
  <a href={fileHref(entry.file, line)}>Open in file</a>
</div>
{#if entry.count > entry.lines.length}
  <p>Rebuild the Explorer index to see all {entry.count} reference lines.</p>
{/if}
{#await loadFileDetail(entry.file)}
  <p>Loading source...</p>
{:then file}
  <div class="snippet">
    {#each file.content.split(/\r?\n/).slice(start - 1, line + 2) as text, i}
      <a class="mono" class:target={start + i === line} href={fileHref(entry.file, start + i)}>
        <span>{start + i}</span><code>{text || ' '}</code>
      </a>
    {/each}
  </div>
{:catch}
  <p>Source unavailable for {entry.file}.</p>
{/await}

<style>
  .bar { display: flex; flex-wrap: wrap; align-items: center; gap: .5rem; margin-bottom: .5rem; }
  .bar a { margin-left: auto; }
  .snippet { overflow-x: auto; background: var(--bg-code); }
  .snippet a { display: flex; color: var(--syn-fg); min-width: max-content; }
  .snippet span { color: var(--text-line-number); padding: 0 1rem; text-align: right; width: 6rem; }
  .snippet code { white-space: pre; font: inherit; }
  .target { background: var(--highlight-line); }
</style>
