<script lang="ts">
  import { cameras as cameraPoints, groups, hull, type Vec } from '../lib/defender';

  let { cameras }: { cameras: boolean } = $props();
  let group = $state('Equipment');
  let points = $derived(cameras ? cameraPoints : groups[group]);
  let selected = $state(0);
  let current = $derived(points[selected]);
  let view = $state('');
  let yaw = $state(0);
  let pitch = $state(0);
  let zoom = $state(1);
  let drag: { x: number; y: number; yaw: number; pitch: number } | null = null;

  function preset(name: string) {
    view = name;
    zoom = 1;
    if (name === 'Side') {
      yaw = 90;
      pitch = 0;
    } else if (name === 'Top') {
      yaw = 0;
      pitch = 90;
    } else {
      yaw = cameras ? 57 : 24;
      pitch = cameras ? 28 : 64;
    }
  }

  $effect(() => {
    preset(cameras ? 'Side' : 'Oblique');
    selected = cameras ? 1 : 0;
  });

  function rotate(e: PointerEvent) {
    if (!drag) return;
    view = '';
    yaw = drag.yaw + (e.clientX - drag.x) * .55;
    pitch = Math.max(-90, Math.min(90, drag.pitch - (e.clientY - drag.y) * .5));
  }

  // Orthographic projection keeps the camera offsets and model to the same scale.
  let project = $derived.by(() => {
    const a = yaw * Math.PI / 180;
    const b = pitch * Math.PI / 180;
    const scale = zoom * (cameras ? 14 : 25);
    const center = cameras ? 14 : .7;
    // Keep the selected point in view as the diagram zooms.
    const focus = Math.max(0, 1 - 1 / zoom);
    const [fx, fy, fz] = current.position;
    return ([x, y, z]: Vec) => {
      x -= focus * fx;
      y -= focus * (fy - (cameras ? 3 : 0));
      z -= focus * (fz - center);
      const along = (z - center) * Math.cos(a) - x * Math.sin(a);
      const up = y - (cameras ? 3 : 0);
      return {
        x: 360 + scale * (x * Math.cos(a) + (z - center) * Math.sin(a)),
        y: 233 - scale * (up * Math.cos(b) - along * Math.sin(b)),
        depth: up * Math.sin(b) - along * Math.cos(b),
      };
    };
  });

  function polygon(vertices: Vec[]) {
    return vertices.map(project).map(p => p.x + ',' + p.y).join(' ');
  }

  let panels = $derived(hull.map(face => ({
    ...face, depth: face.corners.reduce((sum, p) => sum + project(p).depth, 0) / face.corners.length,
  })).sort((a, b) => a.depth - b.depth));
  let marker = $derived(project(current.position));
  let cockpit = $derived(project(cameraPoints[0].position));
  let chase = $derived(project(cameraPoints[1].position));
  const corner: Vec = [0, 0, cameraPoints[1].position[2]];
  let bend = $derived(project(corner));
  let labelX = $derived(marker.x < 360 ? 24 : 696);
  let labelY = $derived(marker.y < 232 ? 36 : 427);
  const gridId = $props.id();
</script>

<section class="diagram" aria-label={cameras ? 'Defender camera positions' : 'Defender hardpoints'}>
  <div class="tools">
    <strong>{cameras ? 'Camera positions' : 'Hardpoint locations'}</strong>
    {#each (cameras ? ['Side', 'Oblique'] : ['Oblique', 'Top', 'Side']) as name}
      <button class="btn" aria-pressed={view === name} class:active={view === name}
        onclick={() => preset(name)}>{name}</button>
    {/each}
    <button class="btn" aria-label="Zoom out" disabled={zoom <= .75} onclick={() => zoom -= .25}>−</button>
    <button class="btn" aria-label="Zoom in" disabled={zoom >= 2} onclick={() => zoom += .25}>+</button>
  </div>
  {#if !cameras}
    <div class="groups">
      {#each Object.keys(groups) as key}
        <button class:chosen={key === group} aria-pressed={key === group}
          onclick={() => { selected = 0; group = key; }}>{key}</button>
      {/each}
    </div>
  {/if}
  <div class="stage">
    <svg viewBox="0 0 720 466" role="img" aria-label="Drag to rotate the schematic. Use the controls to select a point."
      onpointerdown={(e) => {
        e.currentTarget.setPointerCapture(e.pointerId);
        drag = { x: e.clientX, y: e.clientY, yaw, pitch };
      }}
      onpointermove={rotate} onlostpointercapture={() => { drag = null; }}>
      <defs>
        <pattern id={gridId} width="30" height="30" patternUnits="userSpaceOnUse">
          <path d="M30 0H0V30" stroke="#88c9fa" opacity=".12" fill="none" />
        </pattern>
      </defs>
      <rect width="720" height="466" fill={'url(#' + gridId + ')'} />
      <g stroke="#98cbed" stroke-opacity=".46" stroke-linejoin="round" stroke-width=".8">
        {#each panels as face}
          <polygon points={polygon(face.corners)} fill={face.fill} />
        {/each}
      </g>
      {#if cameras}
        <g stroke="#76e7ff" stroke-width="1.6" fill="none">
          <line x1={cockpit.x} y1={cockpit.y} x2={chase.x} y2={chase.y} />
          <polyline stroke-dasharray="6 5" points={polygon([cameraPoints[0].position, corner, cameraPoints[1].position])} />
          {#each [-1, 1] as side}
            <polygon points={polygon([cameraPoints[1].position, [2.4 * side, 8.6, 23], [2.4 * side, 5, 23]])}
              fill="#5edcf5" fill-opacity=".12" />
          {/each}
        </g>
        {#if view === 'Side' && zoom === 1}
          {@const origin = project([0, 0, 0])}
          <text x={(cockpit.x + bend.x) / 2} y={bend.y + 32} text-anchor="middle">34 m aft</text>
          <text x={bend.x + 14} y={(bend.y + chase.y) / 2 + 5}>8 m up</text>
          <path d={'M' + origin.x + ' ' + origin.y + ' v-63'} stroke="#adcce6" />
          <circle cx={origin.x} cy={origin.y} r="4" fill="white" />
          <text x={origin.x} y={origin.y - 76} text-anchor="middle">Model origin</text>
          <text x={cockpit.x} y={cockpit.y + 67} text-anchor="middle">HpCockpit</text>
          <text x={chase.x} y={chase.y - 27} text-anchor="end">Chase camera</text>
          <path d={'M' + project(cameraPoints[2].position).x + ' ' + project(cameraPoints[2].position).y + ' v-87'} stroke="#a7aec4" stroke-dasharray="3 3" />
          <text x={project(cameraPoints[2].position).x - 20} y={project(cameraPoints[2].position).y - 98}
            text-anchor="middle" class="unused">HpCockpitEx</text>
        {/if}
      {/if}
      {#if !cameras}
        {@const [x, y, z] = current.position}
        <g fill="none" stroke="#ffce72">
          <polygon points={polygon(Array.from({ length: 48 }, (_, i) =>
            [x + 1.08 * Math.cos(i * Math.PI / 24), y, z + 1.08 * Math.sin(i * Math.PI / 24)]))}
            stroke-dasharray="4 3" />
          <polyline points={polygon([[x, y - 1.3, z], [x, y + 1.3, z]])} />
        </g>
      {/if}
      {#if !cameras || view !== 'Side' || zoom !== 1}
        <path d={'M' + marker.x + ' ' + marker.y + ' L' + (labelX === 24 ? 204 : 516) + ' ' + (labelY + 10) + ' H' + labelX}
          fill="none" stroke="#ffce72" stroke-width="1.6" />
        <text x={labelX} y={labelY} text-anchor={labelX === 24 ? 'start' : 'end'}>{current.name}</text>
      {/if}
    </svg>
    {#each points as point, i}
      {@const pos = project(point.position)}
      <button class="pin" class:selected={selected === i} class:unused={point.name === 'HpCockpitEx'}
        style:left={pos.x / 7.2 + '%'} style:top={pos.y / 4.66 + '%'}
        aria-label={point.name} title={point.name} aria-pressed={selected === i}
        onclick={() => { selected = i; }}></button>
    {/each}
  </div>
  <div class="readout">
    <div class="select">
      <button class="btn" aria-label="Previous point" onclick={() => selected = (selected + points.length - 1) % points.length}>‹</button>
      <select class="input mono" aria-label="Selected point" bind:value={selected}>
        {#each points as point, i}
          <option value={i}>{point.name}</option>
        {/each}
      </select>
      <button class="btn" aria-label="Next point" onclick={() => selected = (selected + 1) % points.length}>›</button>
    </div>
    <div class="details" aria-live="polite">
      <strong>{current.part}</strong>
      {#if current.item}<span class="mono">{current.item}</span>{/if}
      <span class="mono coords">{current.position.map(n => n.toFixed(2)).join('  /  ')} m</span>
    </div>
  </div>
  <div class="hint">Drag to rotate · Select a marker or use the list · Schematic hull · X right, Y up, Z aft</div>
</section>

<style>
  .diagram { border: 1px solid var(--border); margin: 1.4rem 0; background: var(--bg-elev); }
  .tools, .groups, .readout, .select { display: flex; flex-wrap: wrap; align-items: center; gap: .45rem; }
  .tools, .readout { padding: .8rem 1rem; }
  .tools strong { margin-right: auto; font-size: var(--fs-h3); }
  .groups { padding: 0 .8rem; border-top: 1px solid var(--border); }
  .groups button { background: none; color: var(--text-muted); cursor: pointer; font: inherit; border: 0; border-bottom: 2px solid transparent; padding: .55rem; }
  .groups button.chosen, .groups button:hover { color: var(--accent-text); border-color: var(--accent); }
  .stage { position: relative; overflow: hidden; background: radial-gradient(ellipse at 50% 45%, #19314b 0%, #091728 60%, #06111f); }
  svg { display: block; width: 100%; touch-action: none; cursor: grab; }
  svg:active { cursor: grabbing; }
  text { fill: #f7fbff; font: 600 18px var(--font-body); stroke: #081728; stroke-width: 5px; paint-order: stroke; }
  .unused { --pin: #a7aec4; fill: #a7aec4; }
  .pin {
    position: absolute;
    transform: translate(-50%, -50%);
    border: 0;
    background: none;
    cursor: pointer;
    width: 22px;
    height: 22px;
    display: grid;
    place-items: center;
    padding: 0;
  }
  .pin::before {
    content: '';
    width: 12px;
    height: 12px;
    border-radius: 50%;
    background: radial-gradient(circle at 35% 25%, white, var(--pin, #66eaff) 38%, #193047 94%);
    box-shadow: 0 0 0 1px #e3faff, 0 0 0 3px #081529, 0 0 12px 2px #76ddff73;
  }
  .pin.selected, .pin:hover, .pin:focus-visible { --pin: #ffb82d; z-index: 1; }
  .pin:hover, .pin:focus-visible { z-index: 2; }
  .pin.selected::after, .pin:hover::after {
    content: '';
    position: absolute;
    inset: -3px;
    border: 2px solid #ffcc70;
    border-radius: 50%;
    box-shadow: 0 0 0 1px #0e162a, 0 0 14px #f7ae4a75;
  }
  .details { display: flex; flex-wrap: wrap; gap: .4rem 1rem; align-items: center; font-size: var(--fs-sm); }
  .readout { gap: .8rem 1rem; }
  .coords { color: var(--accent-text); }
  .hint { color: var(--text-muted); padding: 0 1rem .75rem; font-size: var(--fs-sm); }
  .select { flex-wrap: nowrap; max-width: 100%; }
  select { min-width: 0; }
  @media (max-width: 600px) {
    .tools strong { width: 100%; }
    text { font-size: 21px; }
    .tools, .readout { padding: .6rem; }
    .pin::before { width: 8px; height: 8px; }
    .pin.selected::after { inset: 1px; }
  }
</style>
