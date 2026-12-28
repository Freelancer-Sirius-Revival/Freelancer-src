<script lang="ts">
  import PageHeader from '../components/PageHeader.svelte';
  import TileGrid from '../components/TileGrid.svelte';
  import { loadIniBrowserIndex, loadOverview } from '../lib/data';
  import { iniHref, routeToHash } from '../lib/router';
  import { loadTypes } from '../lib/type-list';

  let pageTitle = $state<HTMLHeadingElement>();
  let typeCount = $state<number>();
  let iniFileCount = $state<number>();
  let addressCount = $state<number>();

  // A page whose data is missing keeps its tile and says itself what is missing.
  const noCount = () => undefined;
  loadTypes().then((types) => { typeCount = types.length; }, noCount);
  loadIniBrowserIndex().then((index) => { iniFileCount = index.topics.flatMap((t) => t.files).length; }, noCount);
  loadOverview().then((overview) => { addressCount = overview.stats.retailTaggedCount; }, noCount);

  const counted = (count: number | undefined, one: string, many: string) =>
    count === undefined ? one : `${count.toLocaleString()} ${many}`;

  let tiles = $derived([
    {
      href: routeToHash({ view: 'types' }),
      icon: 'class',
      title: 'Types',
      summary: `${counted(typeCount, 'Classes', 'classes')}, structs and enums of all modules from A to Z.`,
    },
    {
      href: routeToHash({ view: 'ini' }),
      icon: 'data',
      title: 'INI files',
      summary: `${counted(iniFileCount, 'Data files', 'data files')} with their sections and keys, defaults, effects and the code that reads them.`,
    },
    {
      href: iniHref('decomp_extended'),
      icon: 'ui',
      title: 'Settings',
      summary: 'All keys of decomp_extended.ini, which configures the decomp.',
    },
    {
      href: routeToHash({ view: 'search', query: '', tab: 'retail' }),
      icon: 'function',
      title: 'Original addresses',
      summary: `${counted(addressCount, 'Functions', 'functions')} with their address in Freelancer 1.1.`,
    },
  ]);
</script>

<PageHeader heading={pageTitle}>
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span aria-current="page">Reference</span>
</PageHeader>

<section class="card card-body hud">
  <h1 bind:this={pageTitle} tabindex="-1">Reference</h1>
  <p>Complete lists of the types in the source code, the INI files and the addresses of the original.</p>
</section>

<TileGrid {tiles} />

<style>
  h1 { margin: 0; font-size: var(--fs-title); }
  p { margin: 0.6rem 0 0; color: var(--text-lead); }
  section { margin-bottom: 1.5rem; }
</style>
