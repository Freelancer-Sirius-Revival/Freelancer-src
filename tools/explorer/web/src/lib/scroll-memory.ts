/**
 * Scroll position per history entry. Each entry keeps its position in `history.state`; Back,
 * Forward and a reload bring the reader to the place where he left the page. A new entry (a
 * link followed) has no saved position and starts at the top.
 *
 * A page draws its content after its data has loaded, so a restore repeats while the page
 * grows, until the reader scrolls himself or `RESTORE_MS` have passed. Views that scroll to a
 * section or a line of their own ask `isRestoring()` first.
 */

const RESTORE_MS = 5000;
const SAVE_DELAY_MS = 150;
const SETTLE_MS = 400;

let restoreTarget: number | null = null;
let restoreUntil = 0;
let lastGrowth = 0;
let saveTimer = 0;

/** The position saved for the current history entry, if the entry has one. */
export function savedScroll(): number | null {
  const y = (history.state as { scrollY?: unknown } | null)?.scrollY;
  return typeof y === 'number' ? y : null;
}

function save() {
  window.clearTimeout(saveTimer);
  saveTimer = 0;
  if (restoreTarget !== null) return;
  const state = (history.state as Record<string, unknown> | null) ?? {};
  if (state.scrollY === window.scrollY) return;
  history.replaceState({ ...state, scrollY: window.scrollY }, '');
}

function onScroll() {
  // A scroll away from a target the page is tall enough for, while the page has stopped
  // growing, is the reader's own (the scroll bar, a link within the page): the restore ends.
  if (
    restoreTarget !== null &&
    performance.now() - lastGrowth > SETTLE_MS &&
    document.documentElement.scrollHeight - window.innerHeight >= restoreTarget &&
    Math.abs(window.scrollY - restoreTarget) > 2
  ) {
    restoreTarget = null;
  }
  if (saveTimer) window.clearTimeout(saveTimer);
  saveTimer = window.setTimeout(save, SAVE_DELAY_MS);
}

export function stopRestore() {
  restoreTarget = null;
}

function onGrowth() {
  lastGrowth = performance.now();
  applyRestore();
}

function applyRestore() {
  if (restoreTarget === null) return;
  if (performance.now() > restoreUntil) {
    restoreTarget = null;
    return;
  }
  window.scrollTo({ top: restoreTarget });
}

/** True while a saved position is being restored. */
export function isRestoring(): boolean {
  return restoreTarget !== null && performance.now() <= restoreUntil;
}

/** Scrolls to `y` now and again whenever the page grows, for a short while. */
export function restoreScroll(y: number) {
  restoreTarget = y;
  restoreUntil = performance.now() + RESTORE_MS;
  lastGrowth = performance.now();
  applyRestore();
  requestAnimationFrame(applyRestore);
}

/** Starts saving positions; returns the function that stops it. */
export function installScrollMemory(): () => void {
  history.scrollRestoration = 'manual';
  const observer = new ResizeObserver(onGrowth);
  observer.observe(document.body);
  // A click saves at once: the page may change before the delayed save runs.
  const onPointer = () => {
    stopRestore();
    save();
  };
  window.addEventListener('scroll', onScroll, { passive: true });
  window.addEventListener('wheel', stopRestore, { passive: true });
  window.addEventListener('touchstart', stopRestore, { passive: true });
  window.addEventListener('keydown', stopRestore);
  window.addEventListener('pointerdown', onPointer, { capture: true });
  window.addEventListener('pagehide', save);
  return () => {
    observer.disconnect();
    window.removeEventListener('scroll', onScroll);
    window.removeEventListener('wheel', stopRestore);
    window.removeEventListener('touchstart', stopRestore);
    window.removeEventListener('keydown', stopRestore);
    window.removeEventListener('pointerdown', onPointer, { capture: true });
    window.removeEventListener('pagehide', save);
  };
}
