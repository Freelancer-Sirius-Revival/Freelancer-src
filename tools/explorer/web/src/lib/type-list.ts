import { loadSearchCore, loadTypeNotes } from './data';

/** The kinds of types with the name of each in the kind filter. */
export const TYPE_KINDS: Record<string, string> = {
  class: 'Classes',
  struct: 'Structs',
  enum: 'Enums',
  union: 'Unions',
  class_template: 'Class templates',
};

export interface TypeEntry {
  symbolId: string;
  name: string;
  kind: string;
  module: string;
  file: string;
  line: number;
  /** The first sentence of the comment, or empty. */
  note: string;
  /** Types of this name in the file: 1, or a template and its specialisations. */
  count: number;
}

/** Leading underscores do not count for the order. */
const sortName = (type: TypeEntry) => type.name.replace(/^_+/, '');

/** All types from A to Z. A template and its specialisations in one file are one entry. */
export async function loadTypes(): Promise<TypeEntry[]> {
  const [items, notes] = await Promise.all([loadSearchCore(), loadTypeNotes()]);
  const entries = new Map<string, TypeEntry>();
  for (const { kind, name, module, sub, target } of items) {
    if (!(kind in TYPE_KINDS)) continue;
    const colon = sub.lastIndexOf(':');
    const file = sub.slice(0, colon);
    const key = `${file} ${name}`;
    const entry = entries.get(key);
    if (entry) {
      entry.count++;
      continue;
    }
    const line = Number(sub.slice(colon + 1));
    entries.set(key, { symbolId: target, name, kind, module, file, line, note: notes[target] ?? '', count: 1 });
  }
  return [...entries.values()].sort((a, b) =>
    sortName(a).localeCompare(sortName(b), 'en') || a.module.localeCompare(b.module, 'en'));
}

/** The types that have every word of the query in their name, then those that have some in their description. */
export function filterTypes(types: TypeEntry[], query: string, kind: string, module: string): TypeEntry[] {
  const words = query.toLowerCase().split(/\s+/).filter(Boolean);
  const hasWords = (text: string) => words.every((word) => text.toLowerCase().includes(word));
  const found = types.filter((t) => (!kind || t.kind === kind) && (!module || t.module === module) &&
    hasWords(`${t.name} ${t.note}`));
  if (!words.length) return found;
  return [...found.filter((t) => hasWords(t.name)), ...found.filter((t) => !hasWords(t.name))];
}
