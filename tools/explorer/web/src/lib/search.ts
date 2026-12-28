import MiniSearch from 'minisearch';
import { loadRetailIndex, loadSearchCore, loadSearchMembers } from './data';
import { loadSections, searchDocuments, type Sections } from './document-search';
import { docHref, fileHref, guideHref, iniHref, iniSearchHref, moduleHref, routeToHash, symbolHref } from './router';
import type { RetailFunctionEntry, RetailIndex, RetailMatchResult, SearchItem } from './types';

const MODULE_OFFSET_RE = /^\s*([A-Za-z0-9_.-]+)\s*\+\s*(?:0x)?([0-9a-fA-F]+)\s*$/;
const ABS_ADDR_RE = /^\s*(?:0x)?([0-9a-fA-F]{6,8})\s*$/;

/** The text of a query in quotes, which finds only this text. The closing quote can be missing. */
function quotedText(query: string): string | undefined {
  return /^"([^"]+)"?$/.exec(query.trim())?.[1].trim() || undefined;
}

export function isRetailAddressQuery(query: string): boolean {
  const q = query.trim();
  if (!q) return false;
  if (MODULE_OFFSET_RE.test(q)) return true;
  if (/^0x[0-9a-fA-F]{6,8}$/.test(q)) return true;
  if (/^[0-9a-fA-F]{8}$/.test(q) && /[0-9]/.test(q)) return true;
  return false;
}

function findNearestLE(entries: RetailFunctionEntry[], addr: number): RetailFunctionEntry | null {
  let lo = 0;
  let hi = entries.length - 1;
  let best = -1;
  while (lo <= hi) {
    const mid = (lo + hi) >> 1;
    if (entries[mid].address <= addr) {
      best = mid;
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return best >= 0 ? entries[best] : null;
}

export function resolveRetailQuery(query: string, retailIndex: RetailIndex): RetailMatchResult[] {
  const bases = retailIndex.bases;
  const byModule = retailIndex.byModule;

  const aliasToMod = new Map<string, string>();
  for (const [mod, info] of Object.entries(bases)) {
    aliasToMod.set(mod.toLowerCase(), mod);
    aliasToMod.set(info.retailBinary.toLowerCase(), mod);
    for (const a of info.aliases) {
      aliasToMod.set(a.toLowerCase(), mod);
    }
  }

  const mOff = MODULE_OFFSET_RE.exec(query);
  if (mOff) {
    const modTok = mOff[1].toLowerCase();
    const offset = parseInt(mOff[2], 16);
    let mod = aliasToMod.get(modTok);
    if (!mod && !modTok.endsWith('.dll') && !modTok.endsWith('.exe')) {
      mod = aliasToMod.get(`${modTok}.dll`) || aliasToMod.get(`${modTok}.exe`);
    }
    if (!mod) return [];
    const info = bases[mod];
    const targetAddr = info.imageBase + offset;
    const hit = findNearestLE(byModule[mod] || [], targetAddr);
    return [
      {
        module: mod,
        retailBinary: info.retailBinary,
        queryAddress: `0x${targetAddr.toString(16).padStart(8, '0')}`,
        offset: `0x${offset.toString(16)}`,
        match: hit,
        delta: hit ? targetAddr - hit.address : null,
        matchedBy: 'function_start',
      },
    ];
  }

  const mAbs = ABS_ADDR_RE.exec(query);
  if (mAbs) {
    const targetAddr = parseInt(mAbs[1], 16);
    const results: RetailMatchResult[] = [];
    for (const [mod, info] of Object.entries(bases)) {
      if (targetAddr >= info.imageBase && targetAddr < info.end) {
        const hit = findNearestLE(byModule[mod] || [], targetAddr);
        results.push({
          module: mod,
          retailBinary: info.retailBinary,
          queryAddress: `0x${targetAddr.toString(16).padStart(8, '0')}`,
          offset: `0x${(targetAddr - info.imageBase).toString(16)}`,
          match: hit,
          delta: hit ? targetAddr - hit.address : null,
          matchedBy: 'function_start',
        });
      }
    }
    results.sort((a, b) => {
      if ((a.match === null) !== (b.match === null)) return a.match === null ? 1 : -1;
      const da = a.delta ?? 0x7fffffff;
      const db = b.delta ?? 0x7fffffff;
      if (da !== db) return da - db;
      return a.module.localeCompare(b.module);
    });
    return results;
  }

  return [];
}

class ExplorerSearchEngine {
  private ms: MiniSearch<SearchItem>;
  private coreLoaded = false;
  private membersLoaded = false;
  private corePromise: Promise<void> | null = null;
  private membersPromise: Promise<void> | null = null;
  private sections: Sections = [];
  private documentsPromise: Promise<void> | null = null;
  private retailPromise: Promise<RetailIndex> | null = null;
  private retailIndex: RetailIndex | null = null;

  constructor() {
    this.ms = new MiniSearch<SearchItem>({
      fields: ['name', 'shortName', 'sub', 'module', 'retail'],
      storeFields: ['id', 'kind', 'name', 'shortName', 'module', 'sub', 'target', 'retail', 'iniPage'],
      searchOptions: {
        boost: { shortName: 3, name: 2.5, retail: 4, module: 0.8 },
        prefix: true,
        fuzzy: 0.15,
      },
    });
  }

  async ensureCore(): Promise<void> {
    if (this.coreLoaded) return;
    if (!this.corePromise) {
      this.corePromise = loadSearchCore().then((items) => {
        this.ms.addAll(items);
        this.coreLoaded = true;
      });
    }
    return this.corePromise;
  }

  /** The retail address index, loaded on the first address query or the retail tab. */
  ensureRetail(): Promise<RetailIndex> {
    if (!this.retailPromise) {
      this.retailPromise = loadRetailIndex().then(
        (retail) => {
          this.retailIndex = retail;
          return retail;
        },
        (err) => {
          this.retailPromise = null;
          throw err;
        },
      );
    }
    return this.retailPromise;
  }

  async ensureMembers(): Promise<void> {
    await this.ensureCore();
    if (this.membersLoaded) return;
    if (!this.membersPromise) {
      this.membersPromise = loadSearchMembers().then((items) => {
        this.ms.addAll(items);
        this.membersLoaded = true;
      });
    }
    return this.membersPromise;
  }

  get hasMembers(): boolean {
    return this.membersLoaded;
  }

  ensureDocuments(): Promise<void> {
    return this.documentsPromise ??= loadSections().then(sections => {
      this.sections = sections;
    }).catch(error => {
      this.documentsPromise = null;
      throw error;
    });
  }

  getRetailIndex(): RetailIndex | null {
    return this.retailIndex;
  }

  searchText(query: string, limit = 60, kindFilter?: string): SearchItem[] {
    const quoted = quotedText(query);
    const q = quoted ?? query.trim();
    if (!q) return [];
    const exact = quoted !== undefined;
    if (kindFilter === 'docs') return searchDocuments(this.sections, q, limit, exact);
    if (!this.coreLoaded) return [];
    const docs = kindFilter && kindFilter !== 'all'
      ? []
      : searchDocuments(this.sections, q, Number.isFinite(limit) ? 2 : limit, exact);
    const raw = this.searchCode(q, exact, kindFilter, docs.length > 0)
      .slice(0, Math.max(limit * 3, 150));

    // The full name typed comes first (the class CShip before its constructor CShip::CShip),
    // then a short name typed in full, then names that start with the query.
    const ql = q.toLowerCase();
    const matchTier = (item: { name?: string; shortName?: string }): number => {
      const n = (item.name ?? '').toLowerCase();
      const s = (item.shortName ?? '').toLowerCase();
      if (n === ql) return 0;
      if (s === ql) return 1;
      if ((s && s.startsWith(ql)) || (n && n.startsWith(ql))) return 2;
      return 3;
    };
    const isLayoutCheck = (item: { name?: string; shortName?: string }): boolean => {
      const n = (item.name ?? '').toLowerCase();
      const s = (item.shortName ?? '').toLowerCase();
      return n.includes('layoutcheck') || s.includes('layoutcheck');
    };

    raw.sort((a, b) => {
      const itemA = a as unknown as SearchItem;
      const itemB = b as unknown as SearchItem;
      const ta = matchTier(itemA);
      const tb = matchTier(itemB);
      if (ta !== tb) return ta - tb;

      const sa = isLayoutCheck(itemA) ? a.score * 0.1 : a.score;
      const sb = isLayoutCheck(itemB) ? b.score * 0.1 : b.score;
      if (sb !== sa) return sb - sa;
      return b.score - a.score;
    });

    const code = raw.slice(0, limit) as unknown as SearchItem[];
    if (kindFilter && kindFilter !== 'all') return code;
    // Exact code names retain priority. Keep docs visible even with many fuzzy code hits.
    let insert = 0;
    while (insert < 2 && code[insert] && matchTier(code[insert]) < 3) insert++;
    return [...code.slice(0, insert), ...docs.slice(0, 2), ...code.slice(insert), ...docs.slice(2)].slice(0, limit);
  }

  private searchCode(q: string, exact: boolean, kindFilter: string | undefined, docsFound: boolean) {
    const kindMatches = (kind: string) => matchesKindFilter(kind, kindFilter ?? '');
    if (exact) {
      const ql = q.toLowerCase();
      return this.ms.search(MiniSearch.wildcard, {
        filter: (item) => kindMatches(item.kind) &&
          (item.name.toLowerCase().includes(ql) || (item.sub ?? '').toLowerCase().includes(ql)),
      });
    }
    // Every word must match: IClient::Login must not find all other members of IClient.
    const all = this.ms.search(q, { combineWith: 'AND', filter: (item) => kindMatches(item.kind) });
    if (all.length > 0 || docsFound || !this.membersLoaded) return all;
    return this.ms.search(q, { filter: (item) => kindMatches(item.kind) });
  }

  searchRetail(query: string): RetailMatchResult[] {
    if (!this.retailIndex) return [];
    return resolveRetailQuery(query, this.retailIndex);
  }
}

export function searchItemHref(item: SearchItem): string {
  if (item.kind === 'doc') return docHref(item.target, item.section);
  if (item.kind === 'guide') return guideHref(item.target, item.section);
  if (item.kind === 'module') return moduleHref(item.target);
  if (item.kind === 'file') return fileHref(item.target);
  if (item.kind === 'ini_key' || item.kind === 'ini_section') {
    const isKey = item.kind === 'ini_key';
    if (typeof item.iniPage === 'string') {
      const slash = item.iniPage.indexOf('/');
      return iniHref(item.iniPage.slice(0, slash), item.iniPage.slice(slash + 1), isKey ? item.name : undefined);
    }
    if (item.iniPage) return iniSearchHref(isKey ? item.name : `[${item.name}]`);
    return routeToHash({ view: 'search', query: item.name, tab: 'ini', ini: item.target });
  }
  return symbolHref(item.target);
}

/**
 * The text cut into parts, `hit` marking each place where a word of the query occurs (case
 * ignored), so a result list can mark what matched. A query in quotes marks its whole text.
 */
export function matchParts(text: string, query: string): { text: string; hit: boolean }[] {
  const quoted = quotedText(query)?.toLowerCase();
  const words = quoted ? [quoted] : query
    .trim()
    .toLowerCase()
    .split(/[\s:]+/)
    .filter((w) => w.length > 0);
  if (words.length === 0) return [{ text, hit: false }];
  const lower = text.toLowerCase();
  const marked = new Array<boolean>(text.length).fill(false);
  for (const w of words) {
    let at = lower.indexOf(w);
    while (at >= 0) {
      marked.fill(true, at, at + w.length);
      at = lower.indexOf(w, at + w.length);
    }
  }
  const parts: { text: string; hit: boolean }[] = [];
  for (let i = 0; i < text.length; ) {
    let j = i;
    while (j < text.length && marked[j] === marked[i]) j++;
    parts.push({ text: text.slice(i, j), hit: marked[i] });
    i = j;
  }
  return parts;
}

export function matchesKindFilter(kind: string, filter: string): boolean {
  if (!filter || filter === 'all') return true;
  if (filter === 'files') return kind === 'file' || kind === 'module';
  if (filter === 'ini') return kind === 'ini_key' || kind === 'ini_section';
  if (filter === 'symbols') {
    return !['file', 'module', 'ini_key', 'ini_section'].includes(kind);
  }
  return kind === filter;
}

export const searchEngine = new ExplorerSearchEngine();
