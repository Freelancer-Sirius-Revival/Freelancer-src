import { loadDocumentSearch } from './data';
import { headingAnchor } from './guide-headings';
import type { SearchItem } from './types';

// A row of a list with an id of its own, such as a fixed bug.
const LIST_ROW = /^<span id="([^"]+)">([^<]+)<\/span> (.*)$/;

export async function loadSections() {
  const pages = await loadDocumentSearch();
  return pages.flatMap(({ kind, target, title, sections }) => {
    const used = new Map<string, number>();
    const section = (heading: string | undefined, id: string | undefined, body: string) => ({
      kind, target, name: heading ? `${title} / ${heading}` : title, section: id, body,
      heading: (heading ?? title).toLowerCase(),
      path: target.toLowerCase(),
      text: body.toLowerCase(),
    });
    return sections.flatMap(([heading, body]) => {
      const anchor = heading ? headingAnchor(heading, kind === 'doc', used) : undefined;
      const lines = body.split('\n');
      const rows = lines.flatMap(line => {
        const row = LIST_ROW.exec(line);
        return row ? [section(row[2], row[1], row[3])] : [];
      });
      const rest = rows.length ? lines.filter(line => !LIST_ROW.test(line)).join('\n') : body;
      return [section(anchor?.text, anchor?.id, rest), ...rows];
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

/**
 * Match all words within one section, or the whole phrase if `exact` is set. Keep literal INI
 * names, paths and examples intact.
 */
export function searchDocuments(
  sections: Sections, query: string, limit: number, exact = false,
): SearchItem[] {
  const phrase = query.toLowerCase().replace(/\s+/g, ' ');
  const words = phrase.split(' ');
  const key = words.length === 1 && phrase.includes('_');
  const hits = [];
  for (const section of sections) {
    const { heading, path, text } = section;
    const inPath = !section.section && path.includes(phrase);
    let offset = text.indexOf(phrase);
    const inHeading = heading.includes(phrase);
    if (offset < 0 && words.length > 1) offset = text.replaceAll('\n', ' ').indexOf(phrase);
    if (!inHeading && !inPath && offset < 0 &&
      (exact || !words.every(w => heading.includes(w) || text.includes(w)))) continue;
    // INI tables start a row with the key. Prefer that row over mentions in other settings.
    const row = key ? text.indexOf('\n' + phrase + ' ') : -1;
    // Words in one line or table row belong together more often than words far apart.
    const line = offset < 0 ? text.split('\n').find(l => words.every(w => l.includes(w))) : undefined;
    let rank = offset >= 0 ? 2 : line !== undefined ? 3 : 4;
    if (inHeading || inPath || row >= 0) rank = 1;
    if (heading === phrase) rank = 0;
    let pos = row >= 0 ? row + 1 : offset;
    if (pos < 0 && line !== undefined) pos = text.indexOf(line) + Math.min(...words.map(w => line.indexOf(w)));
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
