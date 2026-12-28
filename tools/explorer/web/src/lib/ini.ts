import { marked } from 'marked';
import './bug-notes';
import { repositoryHref } from './guide-headings';
import type { IniBrowserEntry, IniBrowserIndex, IniFile, IniGroup, IniSection } from './types';

/** A key of a data file and all sections that share its table. */
export interface IniKeyHit {
  key: string;
  file: IniBrowserEntry;
  sections: string[];
}

export interface IniMatches {
  files: IniBrowserEntry[];
  sections: { file: IniBrowserEntry; name: string }[];
  keys: IniKeyHit[];
}

const keyLists = new WeakMap<IniBrowserIndex, IniKeyHit[]>();

function allKeys(index: IniBrowserIndex): IniKeyHit[] {
  let list = keyLists.get(index);
  if (list) return list;
  list = [];
  for (const file of index.topics.flatMap((t) => t.files)) {
    const found = new Map<string, IniKeyHit>();
    for (const [section, groups] of file.sections) {
      for (const key of groups.flatMap((g) => file.groups[g])) {
        const hit = found.get(key.toLowerCase());
        if (!hit) found.set(key.toLowerCase(), { key, file, sections: [section] });
        else if (!hit.sections.includes(section)) hit.sections.push(section);
      }
    }
    list.push(...found.values());
  }
  keyLists.set(index, list);
  return list;
}

function rank(name: string, query: string): number {
  const lower = name.toLowerCase();
  if (lower === query) return 0;
  return lower.startsWith(query) ? 1 : 2;
}

/**
 * Files, sections and keys for a query. A key matches when one word is in its name and the other
 * words are in its name, its section or its file ("ship mass"). `[Ship]` finds only sections, and
 * a text in quotes only names with exactly this text.
 */
export function searchIni(index: IniBrowserIndex, query: string): IniMatches {
  const text = query.trim().toLowerCase();
  const inBrackets = /^\[([^\]]+)\]?$/.exec(text)?.[1].trim();
  const quoted = /^"([^"]+)"?$/.exec(text)?.[1].trim();
  const name = inBrackets ?? quoted ?? text;
  const words = inBrackets || quoted ? [name] : name.split(/[\s[\]]+/).filter(Boolean);
  if (!words.length) return { files: [], sections: [], keys: [] };

  const files = index.topics.flatMap((t) => t.files);
  const fileText = (f: IniBrowserEntry) => `${f.name} ${f.title}`.toLowerCase();
  const every = (s: string) => words.every((w) => s.includes(w));
  const sections = files.flatMap((file) =>
    file.sections
      .filter(([section, , aliases]) => every([section, ...(aliases ?? [])].join(' ').toLowerCase()))
      .map(([section]) => ({ file, name: section })),
  );
  sections.sort((a, b) => rank(a.name, name) - rank(b.name, name));
  if (inBrackets) return { files: [], sections, keys: [] };

  const keys = allKeys(index).flatMap((hit): IniKeyHit[] => {
    const key = hit.key.toLowerCase();
    if (!words.some((w) => key.includes(w))) return [];
    const other = words.filter((w) => !key.includes(w) && !fileText(hit.file).includes(w));
    if (!other.length) return [hit];
    const matching = hit.sections.filter((s) => other.every((w) => s.toLowerCase().includes(w)));
    return matching.length ? [{ ...hit, sections: matching }] : [];
  });
  const best = (hit: IniKeyHit) => Math.min(...words.map((w) => rank(hit.key, w)));
  keys.sort((a, b) => best(a) - best(b));
  return { files: files.filter((f) => every(fileText(f))), sections, keys };
}

/** The section of an opened file by its name or another name of it, letter case ignored. */
export function findSection(file: IniFile, name: string): IniSection | undefined {
  const lower = name.toLowerCase();
  return file.sections.find((s) => [s.name, ...(s.aliases ?? [])].some((n) => n.toLowerCase() === lower));
}

/**
 * The data file for a path of a Systems page: the one that names this file, else the one with the
 * most of the sections, because a system or an encounter has a file name of its own. Of several, the
 * one in the same folder.
 */
export function iniFileFor(index: IniBrowserIndex, path: string, sections: string[]): IniBrowserEntry | undefined {
  const files = index.topics.flatMap((t) => t.files);
  const parts = path.toLowerCase().split(/[\\/]/);
  const name = parts.pop()!;
  const named = files.find((f) => `${f.name}, ${f.path}`.toLowerCase().split(/, | and |\\/).includes(name));
  if (named) return named;
  const found = (f: IniBrowserEntry) => sections.filter((s) => hasSection(f, s)).length;
  const most = Math.max(...files.map(found));
  if (!most) return undefined;
  const best = files.filter((f) => found(f) === most);
  const inFolder = best.filter((f) => f.path.toLowerCase().includes(`${parts.join('\\')}\\`));
  if (inFolder.length === 1) return inFolder[0];
  return best.length === 1 ? best[0] : undefined;
}

export function hasSection(file: IniBrowserEntry, name: string): boolean {
  const lower = name.toLowerCase();
  return file.sections.some(([section, , aliases]) => [section, ...(aliases ?? [])].some((n) => n.toLowerCase() === lower));
}

/** One cell of the reference as HTML. Its links are relative to the page of the reference. */
export function iniText(text: string, group: IniGroup): string {
  return marked.parseInline(text, {
    async: false,
    walkTokens: (token) => {
      if (token.type === 'link') token.href = repositoryHref({ sourcePath: group.document }, token.href);
    },
  }) as string;
}
