# pptx-renderer 1.4.0

Draws the slides of PPTX files as HTML/SVG. Used by `integrations/document/web_slide_program.cpp`
inside Qt WebEngine; see `docs/TECH_STACK.md`.

- Source: <https://github.com/aiden0z/pptx-renderer>, npm package `@aiden0z/pptx-renderer` 1.4.0
- License: Apache-2.0 (`LICENSE`); bundled parts: `THIRD_PARTY_NOTICES.md`. The bundle also
  contains JSZip (MIT) and Apache ECharts (Apache-2.0).
- `pptx-renderer.js` is `dist/aiden0z-pptx-renderer.browser.es.js` of that package, unchanged.

To update: replace the files with those of a newer package after checking the integrity hash
npm gives, and run `PresentationInputTest` and `SlideRendererTest`.
