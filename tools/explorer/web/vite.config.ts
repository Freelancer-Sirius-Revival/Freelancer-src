import { defineConfig, type Plugin } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { readFileSync } from 'node:fs';
import { fileURLToPath, URL } from 'node:url';

// Font packages bundled into the UI; their licence texts (SIL Open Font License 1.1) are
// shipped next to the font files as assets/licenses/<package>-LICENSE.txt.
const FONT_PACKAGES = ['barlow', 'barlow-semi-condensed', 'jetbrains-mono'];

function fontLicenses(): Plugin {
  return {
    name: 'font-licenses',
    apply: 'build',
    generateBundle() {
      for (const pkg of FONT_PACKAGES) {
        this.emitFile({
          type: 'asset',
          fileName: `assets/licenses/${pkg}-LICENSE.txt`,
          source: readFileSync(new URL(`./node_modules/@fontsource/${pkg}/LICENSE`, import.meta.url)),
        });
      }
    },
  };
}

export default defineConfig({
  base: './',
  plugins: [svelte(), fontLicenses()],
  resolve: {
    alias: {
      'web-worker': fileURLToPath(new URL('./src/lib/empty-shim.ts', import.meta.url)),
    },
  },
  build: {
    outDir: '../ui',
    emptyOutDir: true,
    copyPublicDir: false,
    sourcemap: false,
    chunkSizeWarningLimit: 1200,
    rollupOptions: {
      output: {
        // Only the graph libraries are grouped; mermaid and shiki are split by their own
        // dynamic imports, so their dependencies shared with the shell (marked) stay out of
        // the first load.
        manualChunks: {
          cytoscape: ['cytoscape', 'cytoscape-elk', 'elkjs'],
        },
      },
    },
  },
});
