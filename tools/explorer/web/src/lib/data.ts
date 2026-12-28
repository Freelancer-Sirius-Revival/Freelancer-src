import type {
  AtlasIndex,
  AtlasModuleIntro,
  AtlasSubject,
  AtlasSymbolIcons,
  AtlasTrail,
  AtlasTree,
  FileDetail,
  FrameCaptureData,
  IniBrowserIndex,
  IniFile,
  IniIndex,
  ModuleDetail,
  OverviewData,
  RetailIndex,
  SearchItem,
  SearchShard,
  SiteVersions,
  SourceFile,
  DocumentEntry,
  GuideDetail,
  GuideIndex,
  SymbolRecord,
} from './types';

const cache = new Map<string, Promise<unknown>>();

function fetchJson<T>(relPath: string): Promise<T> {
  const existing = cache.get(relPath);
  if (existing) return existing as Promise<T>;
  const promise = fetch(`./data/${relPath}`).then(async (res) => {
    if (!res.ok) {
      cache.delete(relPath);
      throw new Error(`Failed to load ${relPath} (HTTP ${res.status})`);
    }
    return (await res.json()) as T;
  });
  cache.set(relPath, promise);
  return promise;
}

export function loadVersions(): Promise<SiteVersions> {
  // Data of an older generator has no such file.
  return fetchJson<SiteVersions>('versions.json').catch(() => ({ current: 'master', versions: [] }));
}

export function loadOverview(): Promise<OverviewData> {
  return fetchJson<OverviewData>('overview.json');
}

/**
 * The shard that holds a symbol: FNV-1a over the UTF-16 code units of the id, ASCII letters
 * folded to lower case. The generator (model_builder.symbol_bucket) computes the same.
 */
export function symbolBucket(symbolId: string, buckets: number): number {
  let h = 0x811c9dc5;
  for (let i = 0; i < symbolId.length; i++) {
    let unit = symbolId.charCodeAt(i);
    if (unit >= 65 && unit <= 90) unit += 32;
    h = Math.imul(h ^ unit, 0x01000193) >>> 0;
  }
  return h % buckets;
}

export function loadModuleDetail(moduleName: string): Promise<ModuleDetail> {
  return fetchJson<ModuleDetail>(`modules/${encodeURIComponent(moduleName)}.json`);
}

function hydrateSymbol(raw: Partial<SymbolRecord>): SymbolRecord {
  return {
    id: raw.id ?? '',
    typeSymbolId: raw.typeSymbolId,
    name: raw.name ?? '',
    qualifiedName: raw.qualifiedName ?? raw.name ?? '',
    kind: raw.kind ?? '',
    module: raw.module ?? '',
    isThirdParty: Boolean(raw.isThirdParty),
    parentId: raw.parentId ?? null,
    declaration: raw.declaration ?? { file: '', line: 1, col: 1 },
    definition: raw.definition ?? null,
    body: raw.body ?? null,
    access: raw.access ?? null,
    virtual: Boolean(raw.virtual),
    pureVirtual: Boolean(raw.pureVirtual),
    static: Boolean(raw.static),
    const: Boolean(raw.const),
    type: raw.type ?? '',
    returnType: raw.returnType ?? '',
    displayName: raw.displayName ?? '',
    offset: raw.offset ?? null,
    size: raw.size ?? null,
    enumValue: raw.enumValue ?? null,
    retailAddress: raw.retailAddress ?? null,
    docComment: raw.docComment ?? '',
    bases: raw.bases ?? [],
    derived: raw.derived ?? [],
    overrides: raw.overrides ?? [],
    overriddenBy: raw.overriddenBy ?? [],
    fields: raw.fields ?? [],
    methods: raw.methods ?? [],
    nestedTypes: raw.nestedTypes ?? [],
    enumerators: raw.enumerators ?? [],
    usedBy: raw.usedBy ?? [],
    refCount: raw.refCount ?? 0,
    guides: raw.guides ?? [],
  };
}

function loadSymbolShard(bucket: number): Promise<Record<string, Partial<SymbolRecord>>> {
  return fetchJson<Record<string, Partial<SymbolRecord>>>(`symbols/${bucket}.json`);
}

export async function loadSymbol(symbolId: string): Promise<SymbolRecord | null> {
  const overview = await loadOverview();
  const shard = await loadSymbolShard(symbolBucket(symbolId, overview.symbolBuckets));
  let raw: Partial<SymbolRecord> | undefined = shard[symbolId];
  if (!raw) {
    // The bucket ignores ASCII case, so an id that differs only in case is in the same shard.
    const low = symbolId.toLowerCase();
    const key = Object.keys(shard).find((k) => k.toLowerCase() === low);
    raw = key ? shard[key] : undefined;
  }
  return raw ? hydrateSymbol(raw) : null;
}

/** The methods of all base classes that a virtual method overrides, the nearest class first. */
export async function loadOverriddenMethods(symbol: SymbolRecord): Promise<SymbolRecord[]> {
  const found = new Map<string, SymbolRecord>();
  const pending = symbol.overrides.flatMap((o) => o.symbolId ?? []);
  for (const id of pending) {
    if (found.has(id)) continue;
    const method = await loadSymbol(id);
    if (!method) continue;
    found.set(id, method);
    pending.push(...method.overrides.flatMap((o) => o.symbolId ?? []));
  }
  return [...found.values()];
}

export function loadFileDetail(filePath: string): Promise<FileDetail> {
  const encoded = filePath
    .split('/')
    .map((seg) => encodeURIComponent(seg))
    .join('/');
  return fetchJson<FileDetail>(`files/${encoded}.json`);
}

export async function loadSourceFiles(): Promise<SourceFile[]> {
  try {
    return await fetchJson<SourceFile[]>('files.json');
  } catch {
    // Older indexes list the complete source tree only in the individual module shards.
    const { modules } = await loadOverview();
    const details = await Promise.all(modules.map(m =>
      loadModuleDetail(m.name).catch(() => loadModuleDetail(m.name.toLowerCase()))
    ));
    return details.flatMap(m => m.files.map((f): SourceFile => [f.path, m.name, f.lines]));
  }
}

const SEARCH_ID_PREFIX: Record<string, string> = { module: 'mod:', file: 'file:', ini_key: 'ini:', ini_section: 'ini:' };

/** Search items from the table rows written by the generator (model_builder.compact_search_items). */
function expandSearchItems(shard: SearchShard): SearchItem[] {
  const { kinds, modules, files, rows } = shard;
  return rows.map(([kindIdx, moduleIdx, name, target, sub, shortName, retail, iniPage]) => {
    const kind = kinds[kindIdx];
    const tgt = target === 0 ? name : target;
    const item: SearchItem = {
      id: (SEARCH_ID_PREFIX[kind] ?? 'sym:') + tgt,
      kind,
      name,
      module: modules[moduleIdx],
      sub: sub === 0 ? tgt : Array.isArray(sub) ? `${files[sub[0]]}:${sub[1]}` : sub,
      target: tgt,
    };
    if (shortName === 0) {
      const cut = name.lastIndexOf('::');
      item.shortName = cut < 0 ? name : name.slice(cut + 2);
    } else if (typeof shortName === 'string') {
      item.shortName = shortName;
    }
    if (retail) item.retail = retail;
    if (iniPage) item.iniPage = iniPage;
    return item;
  });
}

export function loadSearchCore(): Promise<SearchItem[]> {
  return fetchJson<SearchShard>('search_core.json').then(expandSearchItems);
}

export function loadSearchMembers(): Promise<SearchItem[]> {
  return fetchJson<SearchShard>('search_members.json').then(expandSearchItems);
}

/** The first sentence of the comment of each commented type; empty for data of an older generator. */
export function loadTypeNotes(): Promise<Record<string, string>> {
  return fetchJson<Record<string, string>>('type_notes.json').catch(() => ({}));
}

export function loadRetailIndex(): Promise<RetailIndex> {
  return fetchJson<RetailIndex>('retail_index.json');
}

export function loadIniIndex(): Promise<IniIndex> {
  return fetchJson<IniIndex>('ini_index.json');
}

/** Rejects with HTTP 404 for data of a release without the INI browser. */
export function loadIniBrowserIndex(): Promise<IniBrowserIndex> {
  return fetchJson<IniBrowserIndex>('ini/index.json');
}

export function loadIniFile(id: string): Promise<IniFile> {
  return fetchJson<IniFile>(`ini/${encodeURIComponent(id)}.json`);
}

export function loadGuidesIndex(): Promise<GuideIndex> {
  return fetchJson<GuideIndex>('guides/index.json');
}

export function loadDocumentIndex() {
  return fetchJson<{ pages: DocumentEntry[] }>('documents/index.json');
}

export function loadDocumentSearch() {
  return fetchJson<{
    kind: 'doc' | 'guide';
    target: string;
    title: string;
    sections: [heading: string, text: string][];
  }[]>('documents/search.json');
}

export async function loadDocument(sourcePath: string): Promise<GuideDetail> {
  const { pages } = await loadDocumentIndex();
  if (!pages.some((p) => p.sourcePath === sourcePath)) throw new Error('Document not found (HTTP 404)');
  const path = sourcePath.split('/').map(encodeURIComponent).join('/');
  const { title, content } = await fetchJson<{ title: string; content: string }>(`documents/${path}.json`);
  return {
    isDoc: true, sourcePath, slug: sourcePath, title, summary: '', schemaVersion: 1,
    audience: [], tags: [], pipelineTest: false, dependsOn: [], symbols: [], linkedSymbols: [],
    blocks: [{ type: 'markdown', content }],
  };
}

export function loadGuideDetail(slug: string): Promise<GuideDetail> {
  return fetchJson<GuideDetail>(`guides/${encodeURIComponent(slug)}.json`);
}

export function loadFrameCapture(src: string): Promise<FrameCaptureData> {
  const encoded = src
    .split('/')
    .filter((seg) => seg.length > 0)
    .map((seg) => encodeURIComponent(seg))
    .join('/');
  return fetchJson<FrameCaptureData>(`guides/${encoded}`);
}

export function loadAtlasIndex(): Promise<AtlasIndex> {
  return fetchJson<AtlasIndex>('atlas/index.json');
}

export function loadAtlasSubject(slug: string): Promise<AtlasSubject> {
  return fetchJson<AtlasSubject>(`atlas/subject/${encodeURIComponent(slug)}.json`);
}

export function loadAtlasTrail(slug: string): Promise<AtlasTrail> {
  return fetchJson<AtlasTrail>(`atlas/trail/${encodeURIComponent(slug)}.json`);
}

export function loadAtlasTree(slug: string): Promise<AtlasTree> {
  return fetchJson<AtlasTree>(`atlas/tree/${encodeURIComponent(slug)}.json`);
}

/** The start-here text of a module, or null when the module has none. */
export function loadAtlasModuleIntro(moduleName: string): Promise<AtlasModuleIntro | null> {
  return fetchJson<AtlasModuleIntro>(`atlas/module/${encodeURIComponent(moduleName)}.json`).catch(() => null);
}

/** Icon and subject per symbol; empty when the atlas data is absent. */
export function loadAtlasSymbolIcons(): Promise<AtlasSymbolIcons> {
  return fetchJson<AtlasSymbolIcons>('atlas/symbols.json').catch(() => ({}));
}
