import { marked, type Token, type Tokens } from 'marked';
import type { GuideDetail } from './types';

/** A heading of a guide's Markdown text with the anchor id it gets on the page. */
export interface GuideHeading {
  id: string;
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

/**
 * Every heading of the guide's Markdown blocks in page order, with an id that is unique within
 * the guide. renderGuideMarkdown gives the rendered headings the same ids in the same order.
 */
export function guideHeadings(guide: GuideDetail): GuideHeading[] {
  const cached = cache.get(guide);
  if (cached) return cached;
  const used = new Map<string, number>();
  const headings: GuideHeading[] = [];
  guide.blocks.forEach((blk, index) => {
    if (blk.type !== 'markdown') return;
    const tokens = marked.lexer(blk.content);
    marked.walkTokens(tokens, (token: Token) => {
      if (token.type !== 'heading') return;
      const heading = token as Tokens.Heading;
      const text = plainText(heading.text);
      const base = slugify(text);
      const count = used.get(base) ?? 0;
      used.set(base, count + 1);
      headings.push({ id: count === 0 ? base : `${base}-${count + 1}`, text, depth: heading.depth, block: index });
    });
  });
  cache.set(guide, headings);
  return headings;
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
  const html = marked.parse(blk.content, { async: false }) as string;
  return html.replace(/<h([1-6])>([\s\S]*?)<\/h\1>/g, (whole, level: string, inner: string) => {
    const id = ids[next++];
    if (!id) return whole;
    const href = sectionHref(id);
    return `<h${level} id="${id}">${inner}<a class="heading-anchor" href="${href}" aria-label="Link to this section">#</a></h${level}>`;
  });
}
