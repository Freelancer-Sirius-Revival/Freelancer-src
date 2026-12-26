<script lang="ts">
  import { loadFileDetail, loadSymbol } from '../lib/data';
  import { highlightCppLines } from '../lib/highlight';
  import { fileHref, moduleHref, symbolHref } from '../lib/router';
  import type { Theme } from '../lib/theme';
  import type { SymbolRecord } from '../lib/types';

  let { symbolId, externalFile, inPage = false, theme }: {
    symbolId: string;
    externalFile?: string;
    /** Set for a preview that is a part of the page and has no keys of its own. */
    inPage?: boolean;
    theme: Theme;
  } = $props();

  const typeKinds = new Set(['class', 'struct', 'union', 'class_template', 'enum', 'typedef', 'type_alias']);

  async function source(sym: SymbolRecord, theme: Theme) {
    const loc = sym.definition ?? sym.declaration;
    const file = await loadFileDetail(loc.file);
    const [start, end] = sym.body ?? [Math.max(1, loc.line - 2), loc.line + 3];
    const text = file.content.split(/\r?\n/).slice(start - 1, end);
    // Keep even very large definitions scrollable without blocking on tokenization.
    const html = text.length <= 300 ? await highlightCppLines(text.join('\n'), theme) : null;
    return { start, text, html };
  }
</script>

{#if externalFile}
  {#await loadFileDetail(externalFile)}
    Loading {symbolId}…
  {:then file}
    {@const info = file.externalInfo?.[symbolId]}
    {#if info}
      <div class="meta">
        <span class="badge badge-exe">external</span>
        <strong>{info.library}</strong>
        <span class="mono muted">{info.header}</span>
      </div>
      <h2 class="mono">{symbolId}</h2>
      {#if info.signature}<code>{info.signature}</code>{/if}
      <p>{info.description}</p>
      {#if info.url?.startsWith('https://')}
        <a href={info.url} target="_blank" rel="noopener noreferrer">Documentation ↗</a>
      {/if}
    {:else}
      No library information for {symbolId}.
    {/if}
  {:catch}
    Could not load library information for {symbolId}.
  {/await}
{:else}
  {#await loadSymbol(symbolId)}
    Loading {symbolId}…
  {:then sym}
    {#if sym}
      {@const loc = sym.definition ?? sym.declaration}
      {@const isType = typeKinds.has(sym.kind)}
      <div class="meta">
        <span class="badge badge-dll">{sym.kind}</span>
        <a href={moduleHref(sym.module)}>{sym.module}</a>
        {#if sym.size !== null}<span>{sym.size} bytes</span>{/if}
        {#if sym.offset !== null}<span>Offset +0x{sym.offset.toString(16)}</span>{/if}
        {#if sym.enumValue !== null}<span>Value {sym.enumValue}</span>{/if}
        {#if sym.retailAddress}<span class="badge badge-exe mono">{sym.retailAddress}</span>{/if}
      </div>
      <h2 class="mono">
        {#if sym.returnType || (!isType && sym.type)}<span class="muted">{sym.returnType || sym.type} </span>{/if}
        {sym.qualifiedName}{sym.displayName.startsWith(sym.name + '(') ? sym.displayName.slice(sym.name.length) : ''}
      </h2>
      <div class="actions">
        <a class="btn active" href={fileHref(loc.file, loc.line)}>
          Go to {sym.definition ? 'definition' : 'declaration'}
        </a>
        {#if sym.definition && (sym.declaration.file !== loc.file || sym.declaration.line !== loc.line)}
          <a class="btn" href={fileHref(sym.declaration.file, sym.declaration.line)}>Declaration</a>
        {/if}
        <a class="btn" href={symbolHref(sym.id)}>Open {isType ? 'type' : 'symbol'}</a>
        {#if sym.typeSymbolId && sym.typeSymbolId !== sym.id}
          <a class="btn" href={symbolHref(sym.typeSymbolId)} title={sym.typeSymbolId}>
            Open {sym.returnType ? 'return type' : 'type'}
          </a>
        {/if}
      </div>
      {#if sym.docComment}<p class="doc">{sym.docComment}</p>{/if}
      <div class="refs">
        <strong>{sym.refCount.toLocaleString()} xref{sym.refCount === 1 ? '' : 's'} in {sym.usedBy.length} file{sym.usedBy.length === 1 ? '' : 's'}</strong>
        {#each sym.usedBy.slice(0, 3) as ref}
          <a class="mono" href={fileHref(ref.file, ref.lines[0])} title={ref.file}>
            {ref.file.split('/').pop()}:{ref.lines[0]} <span class="muted">({ref.count})</span>
          </a>
        {/each}
      </div>
      <div class="meta">
        <a class="mono" href={fileHref(loc.file, loc.line)}>{loc.file}:{loc.line}</a>
        {#if !inPage}<span class="hint">F2 to focus · Esc to close</span>{/if}
      </div>
      {#await source(sym, theme)}
        Loading source…
      {:then snippet}
        <div class="source" role="region" aria-label="Source preview">
          <table class="code-table">
            <tbody>
              {#each snippet.text as line, i}
                {@const ln = snippet.start + i}
                <tr class:highlighted={ln === loc.line}>
                  <td class="ln"><a href={fileHref(loc.file, ln)}>{ln}</a></td>
                  <td class="code-line">{#if snippet.html}{@html snippet.html[i] || ' '}{:else}{line || ' '}{/if}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {:catch}
        Could not load source from {loc.file}.
      {/await}
    {:else}
      No indexed symbol matches {symbolId}.
    {/if}
  {:catch}
    Could not load the preview. <a href={symbolHref(symbolId)}>Open {symbolId} in Explorer</a>
  {/await}
{/if}

<style>
  .meta, .actions, .refs { display: flex; flex-wrap: wrap; align-items: center; gap: .3rem .6rem; }
  .meta:first-of-type { padding-right: 2rem; }
  .meta, .refs { color: var(--text-muted); font-size: var(--fs-xs); }
  .hint { margin-left: auto; }
  h2 { margin: .35rem 0 .55rem; font-size: var(--fs-btn); }
  .actions { gap: .35rem; }
  .btn { font-size: var(--fs-sm); padding: 0 .65rem; min-height: 30px; }
  .refs { margin: .65rem 0; }
  .refs strong { color: var(--text); font-size: var(--fs-sm); }
  p { margin: .4rem 0; }
  .doc { flex: none; white-space: pre-wrap; max-height: 5rem; overflow: auto; }
  .source {
    margin: .35rem -1rem -.8rem;
    overflow: auto;
    min-height: 4.5rem;
    max-height: min(32vh, 20rem);
    border-top: 1px solid var(--border);
  }
  .code-table { font-size: var(--fs-xs); }
</style>
