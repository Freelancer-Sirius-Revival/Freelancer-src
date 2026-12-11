import type { GuideMediaBlock } from './types';

/** Tallest a picture or clip is drawn in the guide column, in CSS pixels. */
export const MEDIA_MAX_HEIGHT = 540;

/**
 * Inline style that gives a picture or clip its final size before its bytes arrive: the width
 * the column, the file and the height limit allow, and the file's aspect ratio. Empty when the
 * generator did not record the size (the element then gets no style attribute).
 */
export function mediaSizeStyle(block: GuideMediaBlock): string | undefined {
  const { width, height } = block;
  if (!width || !height) return undefined;
  const limitedWidth = Math.round((MEDIA_MAX_HEIGHT * width) / height);
  return `aspect-ratio: ${width} / ${height}; width: min(100%, ${width}px, ${limitedWidth}px);`;
}

/**
 * Svelte action for a guide clip: the clip loads when it comes near the screen and plays while
 * it is in view (unless the reader paused it).
 */
export function lazyClip(video: HTMLVideoElement, src: string) {
  let pausedByReader = false;
  let pausingForView = false;

  const onPause = () => {
    if (!pausingForView) pausedByReader = true;
    pausingForView = false;
  };
  const onPlay = () => {
    pausedByReader = false;
  };
  video.addEventListener('pause', onPause);
  video.addEventListener('play', onPlay);

  const load = () => {
    if (video.getAttribute('src')) return;
    near.disconnect();
    video.preload = 'auto';
    video.src = src;
  };
  const near = new IntersectionObserver(
    (entries) => {
      if (entries.some((e) => e.isIntersecting)) load();
    },
    { rootMargin: '800px 0px' }
  );
  const visible = new IntersectionObserver(
    (entries) => {
      const shown = entries.some((e) => e.isIntersecting);
      if (shown) load();
      if (shown && !pausedByReader && video.paused) {
        video.play().catch(() => {});
      } else if (!shown && !video.paused) {
        pausingForView = true;
        video.pause();
      }
    },
    { threshold: 0.3 }
  );
  near.observe(video);
  visible.observe(video);

  return {
    destroy() {
      near.disconnect();
      visible.disconnect();
      video.removeEventListener('pause', onPause);
      video.removeEventListener('play', onPlay);
    },
  };
}
