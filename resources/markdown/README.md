# Markdown / KaTeX rendering assets

This directory is copied to `share/xournalpp/resources/markdown` by CMake and used by
`MarkdownRenderer` to render “Paste as Markdown (KaTeX)” blocks with a local headless
Microsoft Edge/Chromium.

Third-party components:

- **marked** 18.4.0 — MIT License. Browser bundle: `marked.umd.js`; license: `LICENSE.marked`.
- **KaTeX** 0.16.x — MIT License. `katex.min.js`, `katex.min.css`, `auto-render.min.js`,
  `fonts/`; license: `LICENSE.katex`.

No network access is used while rendering: the page is a local `file://` document with a
Content-Security-Policy that only allows local styles/scripts/fonts and data images.
