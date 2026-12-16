<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import Icon from '../components/Icon.svelte';
  import SourcePath from '../components/SourcePath.svelte';
  import { loadSourceFiles } from '../lib/data';
  import { fileHref, folderHref, moduleHref } from '../lib/router';
  import type { SourceFile } from '../lib/types';

  let { path }: { path: string } = $props();
  let files = $state.raw<SourceFile[]>();
  let error = $state('');
  loadSourceFiles().then(rows => { files = rows; }).catch(e => { error = String(e); });

  let listing = $derived.by(() => {
    const folders = new Map<string, { count: number; lines: number }>();
    const direct: SourceFile[] = [];
    let total = 0;
    for (const [file, module, lines] of files ?? []) {
      if (!file.startsWith(path + '/')) continue;
      total++;
      const relative = file.slice(path.length + 1);
      const slash = relative.indexOf('/');
      if (slash < 0) {
        direct.push([relative, module, lines]);
      } else {
        const name = relative.slice(0, slash);
        const folder = folders.get(name) ?? { count: 0, lines: 0 };
        folder.count++;
        folder.lines += lines;
        folders.set(name, folder);
      }
    }
    return {
      total,
      folders: [...folders].sort(([a], [b]) => a.localeCompare(b)),
      direct: direct.sort(([a], [b]) => a.localeCompare(b)),
    };
  });

  let pageTitle = $state<HTMLHeadingElement>();
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span class="mono"><SourcePath {path} />/</span>
</PageHeader>
<section class="card">
  <div class="card-header">
    <h1 bind:this={pageTitle} tabindex="-1" class="mono"><SourcePath {path} />/</h1>
    {#if files}
      <span class="muted">{listing.total.toLocaleString()} {listing.total === 1 ? 'file' : 'files'} including subfolders</span>
    {/if}
  </div>
  {#if error}
    <div class="notice-banner">{error}</div>
  {:else if !files}
    <div class="card-body muted">Loading folders…</div>
  {:else if !listing.total}
    <div class="card-body">No indexed files in this folder. <a href={folderHref('src')}>Browse src/</a></div>
  {:else}
    <table class="data-table">
      <thead><tr><th>Name</th><th>Contents</th><th>Lines</th></tr></thead>
      <tbody>
        {#each listing.folders as [name, folder]}
          <tr>
            <td><a class="mono" href={folderHref(path + '/' + name)}>{name}/</a></td>
            <td>{folder.count} {folder.count === 1 ? 'file' : 'files'}</td>
            <td>{folder.lines.toLocaleString()}</td>
          </tr>
        {/each}
        {#each listing.direct as [name, module, lines]}
          <tr>
            <td><a class="mono" href={fileHref(path + '/' + name)}><Icon name="file" /> {name}</a></td>
            <td><a class="badge badge-neutral" href={moduleHref(module)}>{module}</a></td>
            <td>{lines.toLocaleString()}</td>
          </tr>
        {/each}
      </tbody>
    </table>
  {/if}
</section>

<style>
  h1 { margin: 0; overflow-wrap: anywhere; }
  td { overflow-wrap: anywhere; }
  td:last-child, th:last-child { text-align: right; white-space: nowrap; }
</style>
