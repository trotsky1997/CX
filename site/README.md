# Project site

The project landing page and the searchable handbook are static HTML. The handbook and the Mintlify project share the MDX files in [manual](../manual). Use Markdown headings, paragraphs, tables, links and fenced examples. The small static renderer does not execute MDX or JSX.

Use Node.js 22.20+ from the repository root.

```sh
cd site
npm ci --ignore-scripts
npm run build
cd ../manual
mint validate
```

The directory `site/dist` is a complete GitHub Pages tree for the project's `gh-pages` branch. It includes an empty `.nojekyll`, per-page canonical addresses, local fonts with licenses, a sitemap and both languages. Set the homepage origin in `site/project.json` to build for a different host. The paths are relative so previews work under a directory.

Set the Mintlify project root to `manual`. Its `docs.json` controls the handbook's navigation in both renderers. Keep content under `manual/zh` parallel to the English paths.

For a local preview serve the build directory over HTTP, for example with `python3 -m http.server --directory site/dist 8000` from the repository root. Check the language toggle, code copying, search, keyboard navigation and narrow viewports before publishing.

### Optional browser interaction test

`npm test` checks the actual generated site and its static navigation.
With Playwright and a Chromium browser installed, run `npm run test:browser`
for real keyboard, search, clipboard, language-switch and responsive menu
interactions against a temporary loopback-only HTTP preview. This does not
publish the site. Use `CHROMIUM_PATH=/path/to/chromium` for an existing browser,
or `PLAYWRIGHT_MODULE=/path/to/playwright` for an existing Playwright installation.
