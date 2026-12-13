<script lang="ts">
  import { folderHref } from '../lib/router';

  let { path }: { path: string } = $props();
  let parts = $derived(path.split('/'));
</script>

{#each parts as part, index}
  {#if index < parts.length - 1}
    <a href={folderHref(parts.slice(0, index + 1).join('/'))}>{part}</a><span class="faint">/</span><wbr />
  {:else}
    {part}
  {/if}
{/each}
