/** The document that the Docs page shows. */
export const DOCS_INDEX = 'docs/README.md';

export type Route =
  | { view: 'overview'; process?: string }
  | { view: 'module'; module: string }
  | { view: 'subsystem'; module: string; path: string }
  | { view: 'folder'; path: string }
  | {
      view: 'file';
      path: string;
      line?: number;
      endLine?: number;
      guide?: string;
      section?: string;
      trail?: string;
      step?: number;
    }
  | { view: 'symbol'; symbolId: string }
  | { view: 'search'; query: string; tab?: string; ini?: string }
  | { view: 'guides'; tag?: string; query?: string }
  | { view: 'doc'; slug: string; section?: string }
  | { view: 'guide'; slug: string; section?: string }
  | { view: 'reference' }
  | { view: 'types'; query?: string; kind?: string; module?: string }
  | { view: 'ini'; file?: string; section?: string; key?: string; query?: string }
  | { view: 'atlas' }
  | { view: 'subject'; slug: string }
  | { view: 'trail'; slug: string; step: number }
  | { view: 'tree'; slug: string };

function stepParam(raw: string | null): number {
  const n = raw ? parseInt(raw, 10) : 1;
  return Number.isFinite(n) && n > 0 ? n : 1;
}

export function parseHash(hash: string): Route {
  const cleaned = hash.replace(/^#\/?/, '');
  const [rawPath, rawQuery] = cleaned.split('?');
  const params = new URLSearchParams(rawQuery || '');
  const path = rawPath || 'overview';

  if (path === '' || path === 'overview') {
    return { view: 'overview', process: params.get('process') || undefined };
  }
  if (path.startsWith('module/')) {
    return { view: 'module', module: decodeURIComponent(path.slice('module/'.length)) };
  }
  if (path.startsWith('subsystem/')) {
    const rest = path.slice('subsystem/'.length);
    const slash = rest.indexOf('/');
    if (slash < 0) {
      return { view: 'subsystem', module: decodeURIComponent(rest), path: '' };
    }
    return {
      view: 'subsystem',
      module: decodeURIComponent(rest.slice(0, slash)),
      path: decodeURIComponent(rest.slice(slash + 1)),
    };
  }
  if (path.startsWith('folder/')) {
    return { view: 'folder', path: decodeURIComponent(path.slice('folder/'.length)) };
  }
  if (path.startsWith('file/')) {
    const filePath = decodeURIComponent(path.slice('file/'.length));
    const lineStr = params.get('line');
    let line: number | undefined;
    let endLine: number | undefined;
    if (lineStr) {
      const m = /^(\d+)(?:-(\d+))?$/.exec(lineStr.trim());
      if (m) {
        const start = parseInt(m[1], 10);
        const end = m[2] ? parseInt(m[2], 10) : undefined;
        if (Number.isFinite(start) && start > 0) {
          line = start;
          if (end !== undefined && Number.isFinite(end) && end >= start) {
            endLine = end;
          }
        }
      }
    }
    return {
      view: 'file',
      path: filePath,
      line,
      endLine,
      guide: params.get('guide') || undefined,
      section: params.get('section') || undefined,
      trail: params.get('trail') || undefined,
      step: params.get('trail') ? stepParam(params.get('step')) : undefined,
    };
  }
  if (path.startsWith('symbol/')) {
    return { view: 'symbol', symbolId: decodeURIComponent(path.slice('symbol/'.length)) };
  }
  if (path === 'search') {
    return {
      view: 'search',
      query: params.get('q') || '',
      tab: params.get('tab') || undefined,
      ini: params.get('ini') || undefined,
    };
  }
  if (path === 'guides' || path === 'stories') {
    return { view: 'guides', tag: params.get('tag') || undefined, query: params.get('q') || undefined };
  }
  if (path === 'docs' || path.startsWith('doc/')) {
    return {
      view: 'doc',
      slug: path === 'docs' ? DOCS_INDEX : decodeURIComponent(path.slice(4)),
      section: params.get('section') || undefined,
    };
  }
  if (path === 'reference') {
    return { view: 'reference' };
  }
  if (path === 'types') {
    return {
      view: 'types',
      query: params.get('q') || undefined,
      kind: params.get('kind') || undefined,
      module: params.get('module') || undefined,
    };
  }
  if (path === 'ini' || path.startsWith('ini/')) {
    return {
      view: 'ini',
      file: decodeURIComponent(path.slice('ini/'.length)) || undefined,
      section: params.get('section') || undefined,
      key: params.get('key') || undefined,
      query: params.get('q') || undefined,
    };
  }
  if (path.startsWith('guide/')) {
    const slug = decodeURIComponent(path.slice('guide/'.length));
    return {
      view: 'guide',
      slug: slug === 'scene-rendering-frame-anatomy' ? 'frame-draw-order' : slug,
      section: params.get('section') || undefined,
    };
  }
  if (path === 'atlas') {
    return { view: 'atlas' };
  }
  if (path.startsWith('atlas/')) {
    return { view: 'subject', slug: decodeURIComponent(path.slice('atlas/'.length)) };
  }
  if (path.startsWith('trail/')) {
    return { view: 'trail', slug: decodeURIComponent(path.slice('trail/'.length)), step: stepParam(params.get('step')) };
  }
  if (path.startsWith('tree/')) {
    return { view: 'tree', slug: decodeURIComponent(path.slice('tree/'.length)) };
  }
  if (path.startsWith('story/')) {
    return { view: 'guide', slug: decodeURIComponent(path.slice('story/'.length)) };
  }
  return { view: 'overview' };
}

export function routeToHash(route: Route): string {
  switch (route.view) {
    case 'overview':
      return route.process ? `#/overview?process=${encodeURIComponent(route.process)}` : '#/overview';
    case 'module':
      return `#/module/${encodeURIComponent(route.module)}`;
    case 'subsystem':
      return route.path
        ? `#/subsystem/${encodeURIComponent(route.module)}/${encodeURIComponent(route.path)}`
        : `#/subsystem/${encodeURIComponent(route.module)}`;
    case 'folder':
      return '#/folder/' + route.path.split('/').map(encodeURIComponent).join('/');
    case 'file': {
      const encoded = route.path
        .split('/')
        .map((s) => encodeURIComponent(s))
        .join('/');
      const sp = new URLSearchParams();
      if (route.line) {
        const range =
          route.endLine && route.endLine > route.line
            ? `${route.line}-${route.endLine}`
            : `${route.line}`;
        sp.set('line', range);
      }
      if (route.guide) sp.set('guide', route.guide);
      if (route.section) sp.set('section', route.section);
      if (route.trail) {
        sp.set('trail', route.trail);
        sp.set('step', String(route.step ?? 1));
      }
      const qs = sp.toString();
      return qs ? `#/file/${encoded}?${qs}` : `#/file/${encoded}`;
    }
    case 'symbol':
      return `#/symbol/${encodeURIComponent(route.symbolId)}`;
    case 'search': {
      const sp = new URLSearchParams();
      if (route.query) sp.set('q', route.query);
      if (route.tab) sp.set('tab', route.tab);
      if (route.ini) sp.set('ini', route.ini);
      const qs = sp.toString();
      return qs ? `#/search?${qs}` : '#/search';
    }
    case 'guides':
      return guidesHref(route.tag, route.query);
    case 'doc': {
      const base = route.slug === DOCS_INDEX
        ? '#/docs'
        : '#/doc/' + route.slug.split('/').map(encodeURIComponent).join('/');
      return route.section ? base + '?section=' + encodeURIComponent(route.section) : base;
    }
    case 'guide':
      return route.section
        ? `#/guide/${encodeURIComponent(route.slug)}?section=${encodeURIComponent(route.section)}`
        : `#/guide/${encodeURIComponent(route.slug)}`;
    case 'reference':
      return '#/reference';
    case 'types': {
      const sp = new URLSearchParams();
      if (route.query) sp.set('q', route.query);
      if (route.kind) sp.set('kind', route.kind);
      if (route.module) sp.set('module', route.module);
      return sp.size ? `#/types?${sp}` : '#/types';
    }
    case 'ini': {
      const sp = new URLSearchParams();
      if (route.section) sp.set('section', route.section);
      if (route.key) sp.set('key', route.key);
      if (route.query) sp.set('q', route.query);
      const base = route.file ? `#/ini/${encodeURIComponent(route.file)}` : '#/ini';
      return sp.size ? `${base}?${sp}` : base;
    }
    case 'atlas':
      return '#/atlas';
    case 'subject':
      return `#/atlas/${encodeURIComponent(route.slug)}`;
    case 'trail':
      return route.step > 1
        ? `#/trail/${encodeURIComponent(route.slug)}?step=${route.step}`
        : `#/trail/${encodeURIComponent(route.slug)}`;
    case 'tree':
      return `#/tree/${encodeURIComponent(route.slug)}`;
  }
}

export function navigate(route: Route): void {
  const target = routeToHash(route);
  if (window.location.hash !== target) {
    window.location.hash = target;
  }
}

/** A link to a file; `from` names the guide and section, or the trail and step, it is opened from. */
export function fileHref(
  path: string,
  line?: number,
  endLine?: number,
  from?: { guide?: string; section?: string; trail?: string; step?: number }
): string {
  return routeToHash({
    view: 'file',
    path,
    line,
    endLine,
    guide: from?.guide,
    section: from?.section,
    trail: from?.trail,
    step: from?.step,
  });
}

export function subjectHref(slug: string): string {
  return routeToHash({ view: 'subject', slug });
}

export function trailHref(slug: string, step = 1): string {
  return routeToHash({ view: 'trail', slug, step });
}

export function treeHref(slug: string): string {
  return routeToHash({ view: 'tree', slug });
}

export function symbolHref(symbolId: string): string {
  return routeToHash({ view: 'symbol', symbolId });
}

export function folderHref(path: string): string {
  return routeToHash({ view: 'folder', path });
}

export function moduleHref(moduleName: string): string {
  return routeToHash({ view: 'module', module: moduleName });
}

export function subsystemHref(moduleName: string, path: string): string {
  return routeToHash({ view: 'subsystem', module: moduleName, path });
}

export function docHref(slug: string, section?: string): string {
  return routeToHash({ view: 'doc', slug, section });
}

/** A data file in the INI browser, one of its sections or a key of the section. */
export function iniHref(file: string, section?: string, key?: string): string {
  return routeToHash({ view: 'ini', file, section, key });
}

/** The INI browser with all keys, sections and files that match the query. */
export function iniSearchHref(query: string): string {
  return routeToHash({ view: 'ini', query });
}

export function guidesHref(tag?: string, query?: string): string {
  const params = new URLSearchParams();
  if (tag) params.set('tag', tag);
  if (query) params.set('q', query);
  return params.size ? '#/guides?' + params.toString() : '#/guides';
}

export function guideHref(slug: string, section?: string): string {
  return routeToHash({ view: 'guide', slug, section });
}
