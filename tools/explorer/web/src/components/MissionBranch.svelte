<script lang="ts">
  import type { GuideMissionBranchBlock } from '../lib/types';

  let { block }: { block: GuideMissionBranchBlock } = $props();
  let distance = $state<number>();
  let triggerState = $state('ACTIVE');
  // Each setting represents an independent heartbeat with the distance trigger armed.
  let metres = $derived(distance ?? Math.floor(block.radius * 0.9));
  let inside = $derived(metres < block.radius);
  let match = $derived(inside ? (triggerState === 'ACTIVE' ? 'ON' : 'OFF') : null);
</script>

<div class="card mission">
  <div class="card-header">
    <label>
      Distance to <code>{block.target}</code> · <strong>{metres} m</strong>
      <input type="range" min="0" max={block.radius * 2} value={metres}
        aria-valuetext="{metres} metres" oninput={(event) => distance = event.currentTarget.valueAsNumber} />
    </label>
    <label>
      <code>{block.watched}</code> before the check
      <select class="input" bind:value={triggerState}>
        <option>ACTIVE</option>
        <option>COMPLETE</option>
        <option>INACTIVE</option>
      </select>
    </label>
  </div>
  <div class="graph" aria-live="polite">
    <div class="node root">
      <code>{block.name}</code>
      {#if inside}
        <span>Sets objective <code>{block.objective}</code> and queues both checks</span>
      {:else}
        <span>Waiting for a distance below {block.radius} m</span>
      {/if}
    </div>
    <div class="branches">
      {#each block.branches as branch}
        {@const selected = match === branch.state}
        <div class="node" class:selected>
          <strong>{block.watched} {branch.state} · {selected ? 'Runs' : inside ? 'Disabled' : 'Idle'}</strong>
          <code>{branch.name}</code>
          <span>{branch.caption}</span>
        </div>
      {/each}
    </div>
  </div>
  <details>
    <summary>Trigger definitions</summary>
    <pre><code>{block.code}</code></pre>
  </details>
</div>

<style>
  .mission { margin: 1.25rem 0; font-size: var(--fs-sm); overflow-wrap: anywhere; }
  label { display: block; min-width: 0; }
  label:first-child { flex: 1 1 21rem; }
  label:last-child { flex: 1 1 12rem; }
  input, select { display: block; width: 100%; margin-top: 0.4rem; accent-color: var(--accent); }
  input { margin-inline: 0; height: 2rem; }
  .graph { padding: 1rem; background: var(--graph-bg); container-type: inline-size; }
  .node {
    display: grid;
    align-content: start;
    gap: 0.35rem;
    position: relative;
    border: 1px solid var(--border);
    padding: 0.8rem;
    background: var(--bg-elev);
    color: var(--text-muted);
  }
  .root { margin: auto; max-width: 30rem; text-align: center; }
  .root, .selected {
    background: var(--accent-soft);
    border-color: var(--accent);
    color: var(--text-heading);
  }
  .root code, .selected strong { color: var(--accent-strong); }
  .branches {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 1rem;
    padding-top: 2rem;
  }
  .branches .node::before {
    content: '';
    position: absolute;
    bottom: 100%;
    height: 1rem;
    width: calc(50% + 0.6rem);
    left: 50%;
    border: solid var(--border);
    border-width: 2px 0 0 2px;
  }
  .branches .node:last-child::before { left: auto; right: 50%; transform: scaleX(-1); }
  .root::after {
    content: '';
    position: absolute;
    top: 100%;
    left: 50%;
    height: 1rem;
    border-left: 2px solid var(--border);
  }
  .graph:has(.selected) .root::after, .branches .selected::before { border-color: var(--accent); }
  @container (max-width: 28rem) {
    .branches { grid-template-columns: 1fr; padding: 1rem 0 0 1rem; }
    .root::after { display: none; }
    .branches .node::before, .branches .node:last-child::before {
      transform: none;
      left: -0.75rem;
      width: 0.75rem;
      bottom: 50%;
      height: calc(50% + 1.1rem);
      border-width: 0 0 2px 2px;
    }
    .branches .node:first-child::after {
      content: '';
      position: absolute;
      top: 50%;
      height: calc(50% + 1px);
      left: -0.75rem;
      border-left: 2px solid var(--border);
    }
  }
  details { border-top: 1px solid var(--border-soft); }
  summary { padding: 0.75rem 1rem; color: var(--accent-text); }
  pre { margin: 0; padding: 1rem; overflow-x: auto; background: var(--bg-code); }
</style>
