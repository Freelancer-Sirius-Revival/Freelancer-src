import { marked, type Token, type Tokens } from 'marked';
import './bug-notes';
import { DOCS_INDEX, docHref, fileHref, guideHref } from './router';
import type { GuideDetail } from './types';

/** A heading of a guide's Markdown text with the anchor id it gets on the page. */
export interface GuideHeading {
  id: string;
  /** The id that GitHub gives the heading. Links in the repository use it. */
  repositoryId: string;
  text: string;
  depth: number;
  /** Index of the Markdown block in `GuideDetail.blocks` that holds the heading. */
  block: number;
}

function slugify(text: string): string {
  const slug = text
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '');
  return slug || 'section';
}

function plainText(markdown: string): string {
  const element = document.createElement('div');
  element.innerHTML = marked.parseInline(markdown, { async: false }) as string;
  return (element.textContent ?? '').trim();
}

const cache = new WeakMap<GuideDetail, GuideHeading[]>();

/** Search links and rendered headings must agree, including repeated section names. */
export function headingAnchor(markdown: string, isDoc: boolean, used: Map<string, number>) {
  const text = plainText(markdown);
  // Repository links use GitHub-style fragments. Keep existing Explorer guide bookmarks.
  const base = isDoc
    ? text.toLowerCase().replace(/[^\p{L}\p{N}_ -]/gu, '').replace(/ /g, '-') || 'section'
    : slugify(text);
  const count = used.get(base) ?? 0;
  used.set(base, count + 1);
  return { id: count === 0 ? base : `${base}-${isDoc ? count : count + 1}`, text };
}

/**
 * Every heading of the guide's Markdown blocks in page order, with an id that is unique within
 * the guide. renderGuideMarkdown gives the rendered headings the same ids in the same order.
 */
export function guideHeadings(guide: GuideDetail): GuideHeading[] {
  const cached = cache.get(guide);
  if (cached) return cached;
  const used = new Map<string, number>();
  const usedInRepository = new Map<string, number>();
  const headings: GuideHeading[] = [];
  guide.blocks.forEach((blk, index) => {
    if (blk.type !== 'markdown') return;
    const tokens = marked.lexer(blk.content);
    marked.walkTokens(tokens, (token: Token) => {
      if (token.type !== 'heading') return;
      const heading = token as Tokens.Heading;
      headings.push({
        ...headingAnchor(heading.text, !!guide.isDoc, used),
        repositoryId: headingAnchor(heading.text, true, usedInRepository).id,
        depth: heading.depth,
        block: index,
      });
    });
  });
  cache.set(guide, headings);
  return headings;
}

/** The id on the page of the section that an address names, by either id of its heading. */
export function sectionId(guide: GuideDetail, section: string): string {
  const headings = guideHeadings(guide);
  const heading = headings.find((h) => h.id === section) ?? headings.find((h) => h.repositoryId === section);
  return heading?.id ?? section;
}

/** The last heading of level 2 or 3 before the given block: the section the block belongs to. */
export function sectionOfBlock(guide: GuideDetail, blockIndex: number): GuideHeading | undefined {
  let section: GuideHeading | undefined;
  for (const heading of guideHeadings(guide)) {
    if (heading.block >= blockIndex) break;
    if (heading.depth === 2 || heading.depth === 3) section = heading;
  }
  return section;
}

// Markdown links are relative to the repository file, while the app uses hash routes.
// Resolve the Markdown tokens only, leaving code samples and existing Explorer links alone.
const EXPLORER_OR_WEB_HREF = /^(?:#\/|\/|[a-z][\w+.-]*:|\.\/data\/)/i;
const REPOSITORY_FILES = 'https://github.com/chaosgrid/Freelancer-Decomp/blob/';
let repositoryRef = 'master';

/** The branch or tag that links to files on GitHub lead to. */
export function setRepositoryRef(ref: string) {
  repositoryRef = ref;
}

/** The lines of a repository file on GitHub, for a file without a page in the Explorer. */
export function repositoryLinesHref(path: string, startLine: number, endLine: number): string {
  return `${REPOSITORY_FILES}${repositoryRef}/${path}#L${startLine}-L${endLine}`;
}

const PUBLISHED_EXPLORER = /^https:\/\/chaosgrid\.github\.io\/Freelancer-Decomp\/(?=#\/)/;

/** The address in the Explorer for a link in the Markdown file `sourcePath`. */
export function repositoryHref({ sourcePath }: { sourcePath: string }, href: string): string {
  // A link to a page of the published Explorer stays in this copy and version.
  href = href.replace(PUBLISHED_EXPLORER, '');
  if (!href || EXPLORER_OR_WEB_HREF.test(href)) return href;
  const target = new URL(href, new URL(sourcePath, location.origin + '/'));
  const path = decodeURIComponent(target.pathname.slice(1));
  const section = decodeURIComponent(target.hash.slice(1)) || undefined;
  if (path.startsWith('src/')) {
    const lines = section?.match(/^L(\d+)(?:-L?(\d+))?$/);
    return fileHref(path, lines ? Number(lines[1]) : undefined, lines?.[2] ? Number(lines[2]) : undefined);
  }
  if (path.startsWith('docs/media/')) return './data/documents/' + target.pathname.slice(1);
  if (path === 'docs/re/') return docHref(DOCS_INDEX, 'module-pages-re');
  const article = path.match(/^docs\/architecture\/(.+)\.md$/);
  if (article && article[1] !== 'README') return guideHref(article[1], section);
  if (path.endsWith('.md') || path === 'LICENSE' || path === 'bin/decomp_extended.ini') {
    return docHref(path, section);
  }
  // The Explorer has no page for the other files.
  return REPOSITORY_FILES + repositoryRef + target.pathname + target.hash;
}

/** The repository path of a link to another file, for example `docs/plugins.md`. */
function linkedFile(guide: GuideDetail, href: string): string | undefined {
  if (!href || href.startsWith('#') || EXPLORER_OR_WEB_HREF.test(href)) return undefined;
  const target = new URL(href, new URL(guide.sourcePath, location.origin + '/'));
  return decodeURIComponent(target.pathname.slice(1));
}

/**
 * Turns each table cell that holds only links into a list with one link per line and the path
 * of its file. Runs before the links are changed to addresses of the Explorer.
 */
function listLinkedFiles(guide: GuideDetail, table: Tokens.Table) {
  for (const cell of table.rows.flat()) {
    const links = cell.tokens.filter((t): t is Tokens.Link => t.type === 'link');
    const onlyLinks = cell.tokens.every((t) => t.type === 'link' || /^(?:, | and )$/.test(t.raw));
    if (!links.length || !onlyLinks) continue;
    const html = (text: string): Tokens.HTML => ({ type: 'html', raw: text, text, pre: false, block: false });
    cell.tokens = [
      html('<ul class="linked-files">'),
      ...links.flatMap((link) => {
        const first = link.tokens[0];
        if (first?.type === 'text') first.text = first.text.charAt(0).toUpperCase() + first.text.slice(1);
        const file = linkedFile(guide, link.href);
        return [html('<li>'), link, html(file ? `<small>${file}</small></li>` : '</li>')];
      }),
      html('</ul>'),
    ];
  }
}

/**
 * Renders one Markdown block of the guide. Each heading gets its id and a link to itself
 * (`sectionHref` builds the address of a section).
 */
export function renderGuideMarkdown(
  guide: GuideDetail,
  blockIndex: number,
  sectionHref: (id: string) => string
): string {
  const blk = guide.blocks[blockIndex];
  if (blk.type !== 'markdown') return '';
  const ids = guideHeadings(guide)
    .filter((h) => h.block === blockIndex)
    .map((h) => h.id);
  let next = 0;
  const tokens = marked.lexer(blk.content);
  if (guide.isDoc && guide.sourcePath === DOCS_INDEX) {
    for (const token of tokens) {
      if (token.type === 'table') listLinkedFiles(guide, token as Tokens.Table);
    }
  }
  marked.walkTokens(tokens, (token) => {
    if (token.type === 'link' || token.type === 'image') {
      token.href = repositoryHref(guide, token.href);
    }
  });
  const html = marked.parser(tokens);
  return html.replace(/<h([1-6])>([\s\S]*?)<\/h\1>/g, (whole, level: string, inner: string) => {
    const id = ids[next++];
    if (!id) return whole;
    const href = sectionHref(id);
    return `<h${level} id="${id}">${inner}<a class="heading-anchor" href="${href}" aria-label="Link to this section">#</a></h${level}>`;
  });
}
