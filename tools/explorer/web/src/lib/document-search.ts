import { loadDocumentSearch } from './data';
import { headingAnchor } from './guide-headings';
import type { SearchItem } from './types';

export async function loadSections() {
  const pages = await loadDocumentSearch();
  return pages.flatMap(({ kind, target, title, sections }) => {
    const used = new Map<string, number>();
    return sections.map(([heading, body]) => {
      const anchor = heading ? headingAnchor(heading, kind === 'doc', used) : undefined;
      const name = anchor ? `${title} / ${anchor.text}` : title;
      return {
        kind, target, name, section: anchor?.id, body,
        heading: (anchor?.text ?? title).toLowerCase(),
        path: target.toLowerCase(),
        text: body.toLowerCase(),
      };
    });
  });
}

export type Sections = Awaited<ReturnType<typeof loadSections>>;

function excerpt(body: string, offset: number): string {
  const line = offset > 0 ? body.lastIndexOf('\n', offset - 1) + 1 : 0;
  let from = Math.max(line, offset - 24);
  if (from > line) {
    const space = body.indexOf(' ', from);
    if (space >= 0 && space < offset) from = space + 1;
  }
  const end = from + 140;
  return (from > line ? '…' : '') + body.slice(from, end).trim() + (end < body.length ? '…' : '');
}

/** Match all words within one section. Keep literal INI names, paths and examples intact. */
export function searchDocuments(sections: Sections, query: string, limit: number): SearchItem[] {
  const phrase = query.toLowerCase().replace(/\s+/g, ' ');
  const words = phrase.split(' ');
  const key = words.length === 1 && phrase.includes('_');
  const hits = [];
  for (const section of sections) {
    const { heading, path, text } = section;
    const inPath = !section.section && path.includes(phrase);
    let offset = text.indexOf(phrase);
    const inHeading = heading.includes(phrase);
    if (!inHeading && !inPath && offset < 0 && !words.every(w => heading.includes(w) || text.includes(w))) continue;
    if (offset < 0 && words.length > 1) offset = text.replaceAll('\n', ' ').indexOf(phrase);
    // INI tables start a row with the key. Prefer that row over mentions in other settings.
    const row = key ? text.indexOf('\n' + phrase + ' ') : -1;
    let rank = offset >= 0 ? 2 : 3;
    if (inHeading || inPath || row >= 0) rank = 1;
    if (heading === phrase) rank = 0;
    let pos = row >= 0 ? row + 1 : offset;
    if (pos < 0) pos = text.indexOf(words.find(w => text.includes(w)) ?? '');
    hits.push({ section, rank, pos });
  }
  hits.sort((a, b) => a.rank - b.rank || a.pos - b.pos);
  const results: SearchItem[] = [];
  const seen = new Set<string>();
  for (const hit of hits) {
    const { kind, target, name, section, body } = hit.section;
    // The dropdown has room for only a few pages. The Docs tab shows every section.
    if (Number.isFinite(limit) && seen.has(target)) continue;
    seen.add(target);
    results.push({
      id: `${kind}:${target}#${section ?? ''}`, kind, target, section, name,
      module: '', sub: excerpt(body, hit.pos) || target,
    });
    if (results.length >= limit) break;
  }
  return results;
}
