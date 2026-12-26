import { marked, type Tokens } from 'marked';
import { iconSvg } from './icons';

/** The first words of a quote that describes one or more bugs of the original game. */
const NOTE_START = /^\*\*Original bugs?, fixed in the decomp:\*\*/;
const BUG_ID = /^[A-Z]{2}-\d{3}$/;

const icon = () => `<span class="icon" aria-hidden="true">${iconSvg('bug')}</span>`;

// Guides and Systems pages mark the bugs of the original game: a quote that starts with the label
// becomes a box, and a link whose text is a bug ID gets a small icon.
marked.use({
  renderer: {
    blockquote(token: Tokens.Blockquote) {
      const first = token.tokens[0];
      if (first?.type !== 'paragraph' || !NOTE_START.test(first.raw)) return false;
      const [head, ...text] = token.tokens;
      return `<aside class="bug-note"><div class="bug-note-head">${icon()}${this.parser.parse([head])}</div>${this.parser.parse(text)}</aside>\n`;
    },
    link(token: Tokens.Link) {
      if (!BUG_ID.test(token.text)) return false;
      return `<a class="bug-link" href="${token.href}" title="Original bug, fixed in the decomp">${icon()}${token.text}</a>`;
    },
  },
});
