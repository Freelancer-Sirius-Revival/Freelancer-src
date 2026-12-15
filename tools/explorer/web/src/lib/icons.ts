// Line icons of the explorer (src/icons/<name>.svg): 24x24, strokes in currentColor, the accent
// detail in the group of class "a" (coloured amber by app.css). The generator checks every icon
// name the atlas content uses against the same folder.
const files = import.meta.glob('../icons/*.svg', { query: '?raw', import: 'default', eager: true }) as Record<
  string,
  string
>;

const ICONS: Record<string, string> = {};
for (const [path, svg] of Object.entries(files)) {
  const name = path.slice(path.lastIndexOf('/') + 1, -'.svg'.length);
  ICONS[name] = svg;
}

export const ICON_NAMES = Object.keys(ICONS).sort();

export function iconSvg(name: string | null | undefined): string {
  return (name && ICONS[name]) || ICONS['class'] || '';
}

const KIND_ICONS: Record<string, string> = {
  class: 'class',
  struct: 'class',
  union: 'class',
  class_template: 'class',
  enum: 'data',
  typedef: 'class',
  function: 'function',
  method: 'function',
  ctor: 'function',
  dtor: 'function',
  conversion: 'function',
  function_template: 'function',
  field: 'data',
  var: 'data',
  enumerator: 'data',
  module: 'module',
  file: 'file',
  doc: 'file',
  guide: 'guide',
  ini_key: 'data',
  ini_section: 'data',
};

/** The icon of a kind of symbol or search result. */
export function kindIcon(kind: string): string {
  return KIND_ICONS[kind] ?? 'class';
}
