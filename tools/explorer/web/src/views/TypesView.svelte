<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import PagedList from '../components/PagedList.svelte';
  import { fileHref, moduleHref, routeToHash, symbolHref, type Route } from '../lib/router';
  import { filterTypes, loadTypes, TYPE_KINDS, type TypeEntry } from '../lib/type-list';

  let { route }: { route: Extract<Route, { view: 'types' }> } = $props();

  let types = $state.raw<TypeEntry[]>();
  let error = $state('');
  let query = $derived(route.query ?? '');
  let kind = $derived(route.kind ?? '');
  let module = $derived(route.module ?? '');
  let pageTitle = $state<HTMLHeadingElement>();

  loadTypes()
    .then((list) => { types = list; })
    .catch((e) => { error = e instanceof Error ? e.message : String(e); });

  let modules = $derived([...new Set(types?.map((t) => t.module))].sort((a, b) => a.localeCompare(b, 'en')));
  let shown = $derived(types ? filterTypes(types, query, kind, module) : []);

  // Back returns to the filtered list without a history entry for each change.
  function saveFilter() {
    history.replaceState(history.state, '', routeToHash({ view: 'types', query, kind, module }));
  }
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <a href="#/reference">Reference</a>
  <span class="sep">/</span>
  <span aria-current="page">Types</span>
</PageHeader>

<section class="card card-body hud head">
  <h1 bind:this={pageTitle} tabindex="-1">Types</h1>
  <div class="filters">
    <input class="input" type="search" bind:value={query} oninput={saveFilter}
      placeholder="Find a type by name or description" aria-label="Find a type by name or description" />
    <select class="input" bind:value={kind} onchange={saveFilter} aria-label="Kind">
      <option value="">All kinds</option>
      {#each Object.entries(TYPE_KINDS) as [value, label]}<option {value}>{label}</option>{/each}
    </select>
    <select class="input" bind:value={module} onchange={saveFilter} aria-label="Module">
      <option value="">All modules</option>
      {#each modules as name}<option value={name}>{name}</option>{/each}
    </select>
  </div>
</section>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !types}
  <p class="muted">Loading types…</p>
{:else}
  <section class="card">
    <PagedList items={shown} filter={[query, kind, module].join('/')} size={100} label="types">
      {#snippet children(rows)}
        <table class="data-table">
          <thead><tr><th>Type</th><th class="kind">Kind</th><th class="module">Module</th><th class="file">File</th></tr></thead>
          <tbody>
            {#each rows as type (type.symbolId)}
              <tr>
                <td>
                  <a class="mono name" href={symbolHref(type.symbolId)}>{type.name}</a>
                  {#if type.count > 1}<span class="muted">{type.count} definitions</span>{/if}
                  {#if type.note}<div class="note">{type.note}</div>{/if}
                </td>
                <td><span class="badge badge-neutral">{type.kind.replace('_', ' ')}</span></td>
                <td><a href={moduleHref(type.module)}>{type.module}</a></td>
                <td><a class="mono" href={fileHref(type.file, type.line)} title={type.file}>{type.file.slice(type.file.lastIndexOf('/') + 1)}<wbr />:{type.line}</a></td>
              </tr>
            {/each}
          </tbody>
        </table>
      {/snippet}
    </PagedList>
  </section>
{/if}

<style>
  h1 { margin: 0; font-size: var(--fs-title); }
  .head {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 0.75rem;
    margin-bottom: 1.5rem;
  }
  .filters { flex: 1 1 32rem; display: flex; flex-wrap: wrap; justify-content: flex-end; gap: 0.5rem; }
  .filters input { flex: 1 1 14rem; max-width: 24rem; }

  table { table-layout: fixed; }
  td { overflow-wrap: anywhere; }
  .kind { width: 8.5rem; }
  .module { width: 9rem; }
  .file { width: 24%; }
  .name { margin-right: 0.4rem; font-weight: 600; }
  .note { margin-top: 0.15rem; color: var(--text-lead); }

  /* On a phone each type is a block of its own. */
  @media (max-width: 760px) {
    .filters input { flex-basis: 100%; max-width: none; }
    .filters select { flex: 1; min-width: 0; }
    table, tbody, tr, td { display: block; }
    thead { display: none; }
    tr { padding: 0.7rem 0; border-bottom: 1px solid var(--border-soft); }
    table.data-table td, table.data-table td:first-child { padding: 0.12rem 1rem; border: 0; }
    td:nth-child(2), td:nth-child(3) { display: inline-block; }
    table.data-table td:nth-child(3) { padding-left: 0; }
  }
</style>
