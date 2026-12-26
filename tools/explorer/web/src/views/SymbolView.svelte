<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import PagedList from '../components/PagedList.svelte';
  import PreviewContent from '../components/PreviewContent.svelte';
  import ReferencePreview from '../components/ReferencePreview.svelte';
  import Icon from '../components/Icon.svelte';
  import { kindIcon } from '../lib/icons';
  import { loadAtlasIndex, loadAtlasSymbolIcons, loadFileDetail, loadOverriddenMethods, loadSymbol } from '../lib/data';
  import { highlightCppLines, codeSpans } from '../lib/highlight';
  import { fileHref, guideHref, moduleHref, navigate, subjectHref, symbolHref } from '../lib/router';
  import type { AtlasIndex, AtlasSymbolIcons, FieldMember, MethodMember, SymbolRecord, UsedByEntry } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    symbolId,
    theme,
  }: {
    symbolId: string;
    theme: Theme;
  } = $props();

  let sym = $state<SymbolRecord | null>(null);
  let referenceFilter = $state('');
  // The open preview: a file of the references or the symbol of an implementation.
  let preview = $state('');
  let overridden = $state.raw<SymbolRecord[]>([]);
  let references = $derived.by(() => {
    const query = referenceFilter.trim().toLowerCase();
    return sym?.usedBy.filter(u => !query || u.file.toLowerCase().includes(query) ||
      u.module.toLowerCase().includes(query)) ?? [];
  });
  let loading = $state(true);
  let notFound = $state(false);
  let error = $state<string | null>(null);
  let bodyLines = $state<string[]>([]);
  let bodyLoading = $state(false);
  let bodyError = $state<string | null>(null);
  let symbolIcons = $state<AtlasSymbolIcons>({});
  let atlasIndex = $state<AtlasIndex | null>(null);
  loadAtlasSymbolIcons().then((m) => { symbolIcons = m; });
  loadAtlasIndex().then((d) => { atlasIndex = d; }).catch(() => {});

  // Systems icon and subject of the symbol, or of the class it belongs to.
  let atlasEntry = $derived(sym ? symbolIcons[sym.id] ?? (sym.parentId ? symbolIcons[sym.parentId] : undefined) : undefined);
  let symIcon = $derived(sym ? (symbolIcons[sym.id]?.[0] ?? kindIcon(sym.kind)) : 'class');
  let subjects = $derived.by(() => {
    if (!atlasEntry || !atlasIndex) return [];
    const slugs = atlasEntry[2] ?? (atlasEntry[1] ? [atlasEntry[1]] : []);
    return slugs.flatMap((slug) => atlasIndex!.subjects.filter((s) => s.slug === slug));
  });
  // A symbol of exactly one subject shows it in the breadcrumb, otherwise as badges.
  let crumbSubject = $derived(subjects.length === 1 ? subjects[0] : undefined);

  const FUNCTION_KINDS = new Set([
    'function',
    'method',
    'ctor',
    'dtor',
    'conversion',
    'function_template',
  ]);

  $effect(() => {
    const targetId = symbolId;
    loading = true;
    notFound = false;
    error = null;
    sym = null;
    preview = '';
    referenceFilter = '';
    let cancelled = false;
    loadSymbol(targetId)
      .then((res) => {
        if (cancelled) return;
        if (!res) notFound = true;
        else sym = res;
      })
      .catch((e) => {
        if (!cancelled) error = e instanceof Error ? e.message : String(e);
      })
      .finally(() => {
        if (!cancelled) loading = false;
      });
    return () => {
      cancelled = true;
    };
  });

  // A call through a base class refers to the method of that class.
  $effect(() => {
    const method = sym;
    overridden = [];
    if (!method?.overrides.length) return;
    let cancelled = false;
    loadOverriddenMethods(method)
      .then((found) => { if (!cancelled) overridden = found; })
      .catch(() => { /* The page also works without these references. */ });
    return () => { cancelled = true; };
  });

  $effect(() => {
    const currentSym = sym;
    const t = theme;
    bodyLines = [];
    bodyError = null;
    if (
      !currentSym ||
      !FUNCTION_KINDS.has(currentSym.kind) ||
      !currentSym.definition ||
      !currentSym.body ||
      currentSym.body[0] < 1 ||
      currentSym.body[1] < currentSym.body[0] ||
      currentSym.body[1] - currentSym.body[0] > 300
    ) {
      bodyLoading = false;
      return;
    }

    const [startLine, endLine] = currentSym.body;
    const defFile = currentSym.definition.file;
    bodyLoading = true;
    let cancelled = false;

    loadFileDetail(defFile)
      .then(async (file) => {
        if (cancelled) return;
        const allLines = file.content.split(/\r?\n/);
        const codeSlice = allLines.slice(startLine - 1, endLine).join('\n');
        const lines = await highlightCppLines(codeSlice, t, codeSpans(file, startLine, endLine), startLine);
        if (!cancelled) bodyLines = lines;
      })
      .catch((e) => {
        if (!cancelled) bodyError = e instanceof Error ? e.message : String(e);
      })
      .finally(() => {
        if (!cancelled) bodyLoading = false;
      });

    return () => {
      cancelled = true;
    };
  });

  const ACCESS_ORDER = ['public', 'protected', 'private'] as const;

  function methodsByAccess(list: MethodMember[], acc: string): MethodMember[] {
    return list.filter((m) => (m.access || 'public') === acc);
  }

  function fieldsByAccess(list: FieldMember[], acc: string): FieldMember[] {
    return list.filter((f) => (f.access || 'private') === acc);
  }

  let hasHierarchy = $derived(Boolean(sym && (sym.bases.length > 0 || sym.derived.length > 0)));
  let isRecord = $derived(
    Boolean(sym && ['class', 'struct', 'union', 'class_template'].includes(sym.kind))
  );
  let hasBodyPreview = $derived(
    Boolean(
      sym &&
        FUNCTION_KINDS.has(sym.kind) &&
        sym.definition &&
        sym.body &&
        sym.body[0] >= 1 &&
        sym.body[1] >= sym.body[0] &&
        sym.body[1] - sym.body[0] <= 300
    )
  );

  let pageTitle = $state<HTMLHeadingElement>();
</script>

{#snippet previewButton(id: string)}
  <button class="btn" aria-expanded={preview === id} onclick={() => { preview = preview === id ? '' : id; }}>
    {preview === id ? 'Close' : 'Preview'}
  </button>
{/snippet}

{#snippet referenceRows(rows: UsedByEntry[], owner: string)}
  {#each rows as u (u.file)}
    {@const id = owner + '|' + u.file}
    <div class="reference">
      <div class="reference-head">
        <a class="badge badge-neutral mono" href={moduleHref(u.module)}>{u.module}</a>
        <a class="mono ref-path" href={fileHref(u.file, u.lines[0])}>{u.file}</a>
        <span class="muted">{u.count} {u.count === 1 ? 'line' : 'lines'}</span>
        {@render previewButton(id)}
      </div>
      {#if preview === id}
        <ReferencePreview entry={u} />
      {:else}
        <div class="lines-cell">
          {#each u.lines.slice(0, 10) as ln}
            <a href={fileHref(u.file, ln)} class="line-pill mono">:{ln}</a>
          {/each}
          {#if u.count > 10}
            <button class="btn" onclick={() => { preview = id; }}>+{u.count - 10} more</button>
          {/if}
        </div>
      {/if}
    </div>
  {/each}
{/snippet}

<PageHeader heading={pageTitle}>
  {#if crumbSubject}
    <a href="#/atlas" class="crumb-icon"><Icon name="atlas" /> Systems</a>
    <span class="sep">/</span>
    <a href={subjectHref(crumbSubject.slug)} class="crumb-icon" title="Game system">
      <Icon name={crumbSubject.icon} /> {crumbSubject.title}
    </a>
  {:else}
    <a href="#/overview">Architecture</a>
  {/if}
  {#if sym}
    <span class="sep">/</span>
    <a href={moduleHref(sym.module)}>{sym.module}</a>
    {#if sym.parentId}
      <span class="sep">/</span>
      <a href={symbolHref(sym.parentId)} class="mono">{sym.parentId}</a>
    {/if}
  {/if}
  <span class="sep">/</span>
  <span class="mono">{sym?.name ?? symbolId}</span>
</PageHeader>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if loading}
  <p class="muted">Loading symbol <code class="mono">{symbolId}</code>…</p>
{:else if notFound || !sym}
  <div class="card card-body">
    <h2>Symbol not found</h2>
    <p class="muted">No indexed symbol matches <code class="mono">{symbolId}</code>.</p>
    <a class="btn" href="#/search?q={encodeURIComponent(symbolId)}">Search for "{symbolId}"</a>
  </div>
{:else}
  <section class="card hud" style="margin-bottom: 1.5rem;">
    <div class="card-body">
      <div class="sym-head">
        <div>
          <div class="badges" style="margin-bottom: 0.75rem;">
            <span class="badge badge-dll kind-badge"><Icon name={symIcon} size={15} />{sym.kind}</span>
            {#if !crumbSubject}
              {#each subjects as subject (subject.slug)}
                <a class="badge badge-neutral kind-badge" href={subjectHref(subject.slug)} title="Game system">
                  <Icon name={subject.icon} size={14} />{subject.title}
                </a>
              {/each}
            {/if}
            <a class="badge badge-neutral mono" href={moduleHref(sym.module)}>{sym.module}</a>
            {#if sym.access}<span class="badge badge-{sym.access}">{sym.access}</span>{/if}
            {#if sym.virtual}<span class="badge badge-virtual">virtual</span>{/if}
            {#if sym.pureVirtual}<span class="badge badge-pure">pure virtual</span>{/if}
            {#if sym.static}<span class="badge badge-neutral">static</span>{/if}
            {#if sym.const}<span class="badge badge-neutral">const</span>{/if}
            {#if sym.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
            {#if sym.retailAddress}
              <span class="badge badge-exe mono" title="Original binary virtual address from // Retail: annotation">
                Retail: {sym.retailAddress}
              </span>
            {/if}
          </div>
          <h1 bind:this={pageTitle} tabindex="-1" class="mono sym-title">
            {#if sym.returnType}
              {#if sym.typeSymbolId}<a href={symbolHref(sym.typeSymbolId)}>{sym.returnType}</a>{:else}<span class="faint">{sym.returnType}</span>{/if}
              {' '}
            {/if}
            {sym.displayName && sym.qualifiedName.includes('::')
              ? `${sym.qualifiedName.slice(0, sym.qualifiedName.lastIndexOf('::') + 2)}${sym.displayName}`
              : (sym.displayName || sym.qualifiedName)}
          </h1>
          {#if sym.type && !sym.displayName}
            <div class="mono muted" style="margin-top: 0.25rem; font-size: var(--fs-sm);">
              Type: {#if sym.typeSymbolId}<a href={symbolHref(sym.typeSymbolId)}>{sym.type}</a>{:else}{sym.type}{/if}
            </div>
          {/if}
        </div>
      </div>

      {#if sym.docComment}
        <div class="doc-block">{sym.docComment}</div>
      {/if}

      <dl class="loc-grid">
        <dt>Declaration</dt>
        <dd class="mono">
          <a href={fileHref(sym.declaration.file, sym.declaration.line)}>
            {sym.declaration.file}:{sym.declaration.line}
          </a>
        </dd>
        {#if sym.definition}
          <dt>Definition</dt>
          <dd class="mono">
            <a href={fileHref(sym.definition.file, sym.definition.line)}>
              {sym.definition.file}:{sym.definition.line}
            </a>
            {#if sym.body}
              <span class="faint"> (lines {sym.body[0]}–{sym.body[1]})</span>
            {/if}
          </dd>
        {/if}
        {#if sym.size !== null}
          <dt>Size (32-bit)</dt>
          <dd class="mono">{sym.size} bytes (0x{sym.size.toString(16)})</dd>
        {/if}
        {#if sym.offset !== null}
          <dt>Field offset</dt>
          <dd class="mono">+0x{sym.offset.toString(16)} ({sym.offset} bytes)</dd>
        {/if}
        {#if sym.enumValue !== null}
          <dt>Value</dt>
          <dd class="mono">{sym.enumValue} (0x{(sym.enumValue >>> 0).toString(16)})</dd>
        {/if}
        <dt>References</dt>
        <dd>
          {sym.refCount.toLocaleString()} across {sym.usedBy.length} file{sym.usedBy.length === 1 ? '' : 's'}
          {#each overridden.filter((m) => m.refCount > 0) as method (method.id)}
            <div>{method.refCount.toLocaleString()} through <a class="mono" href={symbolHref(method.id)}>{method.qualifiedName}</a></div>
          {/each}
        </dd>
      </dl>
    </div>
  </section>

  {#if hasBodyPreview && sym.definition && sym.body}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header">
        <div>
          <h2 style="display: inline;">Implementation</h2>
          <span class="mono faint" style="font-size: var(--fs-xs); margin-left: 0.5rem;">
            {sym.definition.file}:{sym.body[0]}–{sym.body[1]}
          </span>
        </div>
        <a class="btn" href={fileHref(sym.definition.file, sym.body[0], sym.body[1])}>Open in full file →</a>
      </div>
      {#if bodyError}
        <div class="card-body"><div class="notice-banner" style="margin-bottom: 0;">{bodyError}</div></div>
      {:else if bodyLoading && bodyLines.length === 0}
        <p class="muted" style="padding: 1rem; margin: 0;">Loading implementation…</p>
      {:else if bodyLines.length > 0}
        <div style="overflow-x: auto;">
          <table class="code-table">
            <tbody>
              {#each bodyLines as html, idx}
                {@const ln = sym.body[0] + idx}
                <tr>
                  <td class="ln"><a href={fileHref(sym.definition.file, ln)}>{ln}</a></td>
                  <td class="code-line">{@html html || ' '}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {/if}
    </section>
  {/if}

  {#if sym.guides.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Architecture Guides ({sym.guides.length})</h2></div>
      <div class="card-body guide-chips">
        {#each sym.guides as gd}
          <a class="btn active" href={guideHref(gd.slug)}>{gd.title}</a>
        {/each}
      </div>
    </section>
  {/if}

  {#if hasHierarchy}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header">
        <h2>Class Hierarchy ({sym.bases.length} base{sym.bases.length === 1 ? '' : 's'}, {sym.derived.length} derived)</h2>
      </div>
      <div class="card-body">
        <!-- The graph library loads only for a symbol that has a hierarchy to draw. -->
        {#await import('../components/HierarchyGraph.svelte') then { default: HierarchyGraph }}
          <HierarchyGraph
            symbol={sym}
            {theme}
            onNavigateSymbol={(id) => navigate({ view: 'symbol', symbolId: id })}
          />
        {/await}
        <div class="hier-lists">
          {#if sym.bases.length > 0}
            <div>
              <h3 class="sub-h3">Base classes</h3>
              <ul class="plain-list">
                {#each sym.bases as b}
                  <li class="mono">
                    <span class="badge badge-{b.access || 'public'}">{b.access || 'public'}</span>
                    {#if b.symbolId}
                      <a href={symbolHref(b.symbolId)}>{b.name}</a>
                      <span class="faint">({b.module})</span>
                    {:else}
                      <span>{b.name}</span> <span class="faint">(external)</span>
                    {/if}
                  </li>
                {/each}
              </ul>
            </div>
          {/if}
          {#if sym.derived.length > 0}
            <div>
              <h3 class="sub-h3">Derived classes ({sym.derived.length})</h3>
              <ul class="plain-list">
                {#each sym.derived as d}
                  <li class="mono">
                    <a href={symbolHref(d.symbolId)}>{d.name}</a>
                    <span class="faint">({d.module})</span>
                  </li>
                {/each}
              </ul>
            </div>
          {/if}
        </div>
      </div>
    </section>
  {/if}

  {#if sym.overrides.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Overrides</h2></div>
      <div class="card-body">
        <ul class="plain-list">
          {#each sym.overrides as ov}
            <li class="mono">
              {#if ov.symbolId}
                <a href={symbolHref(ov.symbolId)}>{ov.name}</a> <span class="faint">({ov.module})</span>
              {:else}
                <span>{ov.name}</span> <span class="faint">(external)</span>
              {/if}
            </li>
          {/each}
        </ul>
      </div>
    </section>
  {/if}

  {#if sym.overriddenBy.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Implementations in derived classes ({sym.overriddenBy.length})</h2></div>
      <PagedList items={sym.overriddenBy} label="implementations" size={20}>
        {#snippet children(rows)}
          {#each rows as ov (ov.symbolId)}
            <div class="reference">
              <div class="reference-head">
                <a class="badge badge-neutral mono" href={moduleHref(ov.module)}>{ov.module}</a>
                <a class="mono ref-path" href={symbolHref(ov.symbolId)}>{ov.name}</a>
                {@render previewButton(ov.symbolId)}
              </div>
              {#if preview === ov.symbolId}
                <div class="method-preview"><PreviewContent symbolId={ov.symbolId} inPage {theme} /></div>
              {:else}
                {#await loadSymbol(ov.symbolId) then method}
                  {@const loc = method?.definition ?? method?.declaration}
                  {#if loc}<a class="mono location" href={fileHref(loc.file, loc.line)}>{loc.file}:{loc.line}</a>{/if}
                {/await}
              {/if}
            </div>
          {/each}
        {/snippet}
      </PagedList>
    </section>
  {/if}

  {#if isRecord}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header">
        <h2>Members ({sym.methods.length} methods · {sym.fields.length} fields{#if sym.nestedTypes.length > 0} · {sym.nestedTypes.length} nested types{/if})</h2>
      </div>
      <div class="card-body">
        {#each ACCESS_ORDER as acc}
          {@const accMethods = methodsByAccess(sym.methods, acc)}
          {@const accFields = fieldsByAccess(sym.fields, acc)}
          {#if accMethods.length > 0 || accFields.length > 0}
            <div class="access-group">
              <h3><span class="badge badge-{acc}">{acc}</span></h3>

              {#if accFields.length > 0}
                <h4 class="sub-h3">Fields ({accFields.length})</h4>
                <div style="overflow-x: auto; margin-bottom: 0.75rem;">
                  <table class="data-table">
                    <thead>
                      <tr><th>Offset</th><th>Name</th><th>Type</th></tr>
                    </thead>
                    <tbody>
                      {#each accFields as f}
                        <tr>
                          <td class="mono faint">{f.static ? 'static' : f.offset !== null ? `+0x${f.offset.toString(16)}` : '—'}</td>
                          <td class="mono">
                            <a href={symbolHref(f.symbolId)}>{f.name}</a>
                            {#if f.doc}
                              <div class="member-doc muted">{f.doc}</div>
                            {/if}
                          </td>
                          <td class="mono muted">{f.type}</td>
                        </tr>
                      {/each}
                    </tbody>
                  </table>
                </div>
              {/if}

              {#if accMethods.length > 0}
                <h4 class="sub-h3">Methods ({accMethods.length})</h4>
                <div style="overflow-x: auto;">
                  <table class="data-table">
                    <thead>
                      <tr><th>Qualifiers</th><th>Signature</th><th>Retail</th><th>Definition</th></tr>
                    </thead>
                    <tbody>
                      {#each accMethods as m}
                        <tr>
                          <td>
                            {#if m.virtual}<span class="badge badge-virtual">virtual</span>{/if}
                            {#if m.pureVirtual}<span class="badge badge-pure">=0</span>{/if}
                            {#if m.static}<span class="badge badge-neutral">static</span>{/if}
                            {#if m.const}<span class="badge badge-neutral">const</span>{/if}
                          </td>
                          <td class="mono">
                            {#if m.returnType}<span class="faint">{m.returnType} </span>{/if}
                            <a href={symbolHref(m.symbolId)}>{m.displayName}</a>
                            {#if m.doc}
                              <div class="member-doc muted">{m.doc}</div>
                            {/if}
                          </td>
                          <td class="mono faint">{m.retailAddress ?? '—'}</td>
                          <td class="mono">
                            {#if m.definition}
                              <a href={fileHref(m.definition.file, m.definition.line)}>
                                {m.definition.file.split('/').pop()}:{m.definition.line}
                              </a>
                            {:else}
                              <span class="faint">—</span>
                            {/if}
                          </td>
                        </tr>
                      {/each}
                    </tbody>
                  </table>
                </div>
              {/if}
            </div>
          {/if}
        {/each}

        {#if sym.nestedTypes.length > 0}
          <div class="access-group">
            <h4 class="sub-h3">Nested types ({sym.nestedTypes.length})</h4>
            <div class="guide-chips">
              {#each sym.nestedTypes as nt}
                <a class="badge badge-neutral mono" href={symbolHref(nt.symbolId)}>{nt.kind} {nt.name}</a>
              {/each}
            </div>
          </div>
        {/if}
      </div>
    </section>
  {/if}

  {#if sym.enumerators.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Enumerators ({sym.enumerators.length})</h2></div>
      <table class="data-table">
        <thead>
          <tr><th>Name</th><th>Value (dec)</th><th>Value (hex)</th></tr>
        </thead>
        <tbody>
          {#each sym.enumerators as en}
            <tr>
              <td class="mono"><a href={symbolHref(en.symbolId)}>{en.name}</a></td>
              <td class="mono">{en.value ?? '—'}</td>
              <td class="mono faint">{en.value !== null ? `0x${(en.value >>> 0).toString(16)}` : '—'}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    </section>
  {/if}

  <section class="card">
    <div class="card-header">
      <h2>Referencing files ({references.length} of {sym.usedBy.length})</h2>
      {#if sym.usedBy.length}
        <input type="search" class="input" placeholder="Filter by file or module"
          aria-label="Filter referencing files" bind:value={referenceFilter} />
      {/if}
    </div>
    <PagedList items={references} filter={referenceFilter} label="referencing files" size={30}>
      {#snippet children(rows)}
        {@render referenceRows(rows, '')}
      {/snippet}
    </PagedList>
  </section>

  {#each overridden as method (method.id)}
    {#if method.usedBy.length > 0}
      <section class="card" style="margin-top: 1.5rem;">
        <div class="card-header">
          <h2>Files that use {method.qualifiedName} ({method.usedBy.length})</h2>
        </div>
        <p class="muted base-note">A call of this base class method can run the implementation on this page.</p>
        <PagedList items={method.usedBy} label={'files that use ' + method.qualifiedName} size={30}>
          {#snippet children(rows)}
            {@render referenceRows(rows, method.id)}
          {/snippet}
        </PagedList>
      </section>
    {/if}
  {/each}
{/if}

<style>
  .crumb-icon {
    display: inline-flex;
    align-items: center;
    gap: 0.4rem;
  }
  .kind-badge {
    gap: 0.35rem;
  }
  .badges {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
  }
  .sym-title {
    margin: 0;
    font-size: var(--fs-h3);
    word-break: break-word;
  }
  .doc-block {
    margin-top: 1rem;
  }
  .loc-grid {
    display: grid;
    grid-template-columns: 120px minmax(0, 1fr);
    gap: 0.45rem 0.9rem;
    margin: 1rem 0 0;
    padding-top: 0.9rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
  }
  .loc-grid dt {
    color: var(--text-muted);
  }
  .loc-grid dd {
    margin: 0;
    overflow-wrap: anywhere;
  }
  .loc-grid dd.mono {
    font-size: var(--fs-sm);
  }
  .guide-chips {
    display: flex;
    flex-wrap: wrap;
    gap: 0.5rem;
  }
  .hier-lists {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 1rem 1.5rem;
    margin-top: 1rem;
  }
  @media (max-width: 800px) {
    .hier-lists {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .sub-h3 {
    margin: 0.6rem 0 0.45rem;
    font-family: var(--font-body);
    font-size: var(--fs-label);
    font-weight: 600;
    letter-spacing: var(--ls-label);
    color: var(--text-muted);
  }
  .plain-list {
    list-style: none;
    padding: 0;
    margin: 0;
    font-size: var(--fs-sm);
    display: flex;
    flex-direction: column;
    gap: 0.35rem;
  }
  .access-group {
    margin-bottom: 1.4rem;
  }
  .access-group h3 {
    margin: 0 0 0.5rem;
  }
  .reference { padding: .8rem 1rem; border-top: 1px solid var(--border-soft); }
  .reference-head { display: flex; align-items: center; flex-wrap: wrap; gap: .6rem; margin-bottom: .5rem; }
  .ref-path { flex: 1 1 15rem; overflow-wrap: anywhere; }
  .location { font-size: var(--fs-sm); color: var(--text-muted); overflow-wrap: anywhere; }
  .method-preview { padding: .6rem 1rem .8rem; border: 1px solid var(--border-soft); }
  .base-note { margin: 0; padding: .8rem 1rem; }
  .lines-cell {
    display: flex;
    flex-wrap: wrap;
    gap: 0.3rem;
  }
  .line-pill {
    font-size: var(--fs-xs);
    padding: 0.05rem 0.35rem;
    background: var(--bg-muted);
    border: 1px solid var(--border-soft);
  }
  .member-doc {
    font-family: var(--font-body);
    font-size: var(--fs-sm);
    margin-top: 0.2rem;
    white-space: pre-wrap;
    line-height: var(--lh-ui);
  }
</style>
