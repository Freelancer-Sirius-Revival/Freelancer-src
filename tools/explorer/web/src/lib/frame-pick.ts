import type { FrameCaptureData } from './types';

export interface FramePoint {
  x: number;
  y: number;
}

/**
 * fl_probe reduces a rectangle of full-resolution pixels to one mask cell.
 * A nonzero value means at least one pixel changed, even if a later draw covered it.
 */
export async function drawsAtPoint(
  data: FrameCaptureData,
  point: FramePoint,
  url: (path: string) => string,
  signal: AbortSignal,
) {
  const { width, height, thumbWidth, thumbHeight } = data.capture;
  // Inverse of the probe's floor(cell * width / thumbWidth) boundaries.
  const x = Math.ceil((point.x + 1) * thumbWidth / width) - 1;
  const y = Math.ceil((point.y + 1) * thumbHeight / height) - 1;
  const left = Math.floor(x * width / thumbWidth);
  const right = Math.floor((x + 1) * width / thumbWidth);
  const top = Math.floor(y * height / thumbHeight);
  const bottom = Math.floor((y + 1) * height / thumbHeight);

  // Bounds in frame.json are rounded to four decimal places.
  const candidates = data.draws.flatMap((draw, index) => {
    if (!draw.changedPixels) return [];
    if (draw.bbox) {
      const [x0, y0, x1, y1] = draw.bbox;
      if (x0 > right / width + 0.0001 || y0 > bottom / height + 0.0001 ||
          x1 < left / width - 0.0001 || y1 < top / height - 0.0001) return [];
    }
    return [index];
  });

  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = 1;
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  if (!ctx) throw new Error('Canvas unavailable');
  const hits: number[] = [];
  let missing = 0;
  async function checkMasks() {
    while (!signal.aborted && candidates.length) {
      const index = candidates.pop()!;
      const mask = new Image();
      mask.src = url(data.draws[index].mask);
      try {
        await mask.decode();
        if (signal.aborted) return;
        ctx!.drawImage(mask, x, y, 1, 1, 0, 0, 1, 1);
        if (ctx!.getImageData(0, 0, 1, 1).data[0]) hits.push(index);
      } catch {
        missing++;
      }
    }
  }
  await Promise.all(Array.from({ length: 4 }, checkMasks));
  return { hits: hits.sort((a, b) => b - a), missing, width: right - left, height: bottom - top };
}
