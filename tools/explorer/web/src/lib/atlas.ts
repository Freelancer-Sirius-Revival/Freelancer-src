import { marked } from 'marked';
import './bug-notes';
import type { AtlasRef, AtlasSymbolIcons, AtlasTreeNode, SearchItem } from './types';
import { fileHref, symbolHref } from './router';
import { kindIcon } from './icons';

/** Atlas prose (Markdown whose [[references]] the generator has turned into links). */
export function atlasMarkdown(text: string): string {
  return marked.parse(text, { async: false }) as string;
}

/** One line of atlas text without a paragraph around it. */
export function atlasInline(text: string): string {
  return marked.parseInline(text, { async: false }) as string;
}

/** Icon of a search result: the atlas icon of the symbol when it has one, else that of its kind. */
export function searchItemIcon(item: SearchItem, icons: AtlasSymbolIcons): string {
  if (item.kind === 'module' || item.kind === 'file' || item.kind.startsWith('ini')) return kindIcon(item.kind);
  return icons[item.target]?.[0] ?? kindIcon(item.kind);
}

export function refHref(ref: AtlasRef): string {
  return ref.kind === 'file' ? fileHref(ref.target) : symbolHref(ref.target);
}

export function refIcon(ref: AtlasRef): string {
  return ref.icon || kindIcon(ref.symbolKind);
}

/** Positions of the nodes of a family tree drawn from left to right. */
export interface TreeLayoutNode {
  node: AtlasTreeNode;
  depth: number;
  x: number;
  y: number;
  parent: TreeLayoutNode | null;
}

export interface TreeLayout {
  nodes: TreeLayoutNode[];
  width: number;
  height: number;
}

/**
 * Leaves take consecutive rows in depth-first order; a parent sits level with its first child,
 * so the root of a tall tree is at the top of the diagram. Columns are one depth level each.
 */
export function layoutTree(
  root: AtlasTreeNode,
  nodeWidth: number,
  nodeHeight: number,
  gapX: number,
  gapY: number
): TreeLayout {
  const nodes: TreeLayoutNode[] = [];
  let row = 0;
  let maxDepth = 0;

  function place(node: AtlasTreeNode, depth: number, parent: TreeLayoutNode | null): TreeLayoutNode {
    const item: TreeLayoutNode = { node, depth, x: depth * (nodeWidth + gapX), y: 0, parent };
    nodes.push(item);
    maxDepth = Math.max(maxDepth, depth);
    if (node.children.length === 0) {
      item.y = row * (nodeHeight + gapY);
      row++;
      return item;
    }
    const kids = node.children.map((child) => place(child, depth + 1, item));
    item.y = kids[0].y;
    return item;
  }

  place(root, 0, null);
  return {
    nodes,
    width: (maxDepth + 1) * nodeWidth + maxDepth * gapX,
    height: Math.max(1, row) * (nodeHeight + gapY) - gapY,
  };
}

/** Depth-first list of a tree with the depth of each node, for the class outline. */
export function flattenTree(root: AtlasTreeNode): { node: AtlasTreeNode; depth: number; last: boolean }[] {
  const out: { node: AtlasTreeNode; depth: number; last: boolean }[] = [];
  function walk(node: AtlasTreeNode, depth: number, last: boolean) {
    out.push({ node, depth, last });
    node.children.forEach((child, i) => walk(child, depth + 1, i === node.children.length - 1));
  }
  walk(root, 0, true);
  return out;
}
