<script lang="ts">
  import { iconSvg } from '../lib/icons';

  let {
    name,
    size = 16,
    label,
  }: {
    name: string | null | undefined;
    size?: number;
    /** Text for screen readers; without it the icon is decoration. */
    label?: string;
  } = $props();
</script>

<span
  class="icon"
  style="width: {size}px; height: {size}px;"
  role={label ? 'img' : undefined}
  aria-label={label}
  aria-hidden={label ? undefined : 'true'}
  title={label}
>
  {@html iconSvg(name)}
</span>
