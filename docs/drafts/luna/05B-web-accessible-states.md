# 05B — web accessible states and keyboard contract (draft)

## Scope

This is a reader-facing contract for the existing static CX Index web fixture.
It covers the result view's empty, error, and partial-coverage states, plus the
keyboard behaviors already represented by the source. It does not claim browser
acceptance, live API behavior, or an accessibility audit.

## Existing implementation references

- `cx-index/web/index.html`: the page has a skip link to `#main`; search forms
  have visible programmatic labels (`top-q`, `hero-q`, and `api-query`); result
  count and state status nodes use `role="status"` and `aria-live="polite"`;
  the error container uses `role="alert"`; and the no-JavaScript message is in
  `<noscript>`.
- `cx-index/web/index.html`: `#coverage` explains that fixture coverage is
  partial and that missing records are not proof of absence. `#empty-state`
  says there are no matching records and offers `#reset-empty`; `#error-state`
  says the query is unavailable, exposes `#error-detail`, and offers
  `#reset-error`. These are separate containers, so an empty result is not
  announced as an error.
- `cx-index/web/app.mjs` (`render`): `query(state)` selects the result kind;
  it shows `#result-list` only for `results`, `#empty-state` only for `empty`,
  and `#error-state` only for `error`. It keeps `#coverage` visible except for
  an error and writes the count/error explanation into the live regions.
- `cx-index/web/app.mjs` (search submit and final `keydown` listener): submitting
  a search calls `navigate(...)` and focuses `#result-heading` (`tabindex="-1"`)
  so keyboard users enter the new result context. In fixture mode, pressing `/`
  focuses `#top-q` only outside `INPUT`, `TEXTAREA`, and `SELECT` controls or
  content-editable elements, and only without Ctrl, Meta, or Alt; the shortcut
  is prevented from changing the page.
- `cx-index/web/app.mjs` (`table` and API list renderers): generated tables have
  column-scoped headers. Long generated tables are wrapped in a focusable
  `role="region"` with an explicit `aria-label` ending in “table (scrollable)”.
  This gives keyboard users a named scroll region without pretending the
  relationship projection is complete.
- `cx-index/web/tests/browser_fixture.py`: the existing optional browser fixture
  observes `/` search focus, result-heading focus, separate empty/error states,
  recovery, partial-coverage text, and a 320px viewport. It is browser
  acceptance, not the source-level test added for this draft.

## Reader-facing contract

1. A partial fixture must say that coverage is partial and that absence is not
   proof of nonexistence. This message remains reader-visible for ordinary
   results and empty searches.
2. A valid search with zero matching records is an empty state: announce “No
   matching records”, keep the error state hidden, and provide a clear/reset
   action.
3. An invalid/unavailable query is an error state: expose the reason through
   the alert container, keep the empty state hidden, and provide recovery to
   the explicitly available fixture. It must not silently substitute data.
4. Result-count and asynchronous status text must remain polite live status;
   the error message must remain assertive via `role="alert"`.
5. Keyboard users can press `/` from a non-editable page context to reach the
   top search field. After submitting a search, focus moves to the results
   heading. Existing controls and links remain native keyboard controls.
6. A wide generated table that needs horizontal scrolling is a named,
   focusable region. The label must identify the content and that it is
   scrollable; the source remains explicit about partial/unknown coverage.

## Small source-level check

`tests/luna_05b_web_accessible_states.py` reads the real `index.html` and
`app.mjs` and checks the positive contract plus negative controls (empty and
error are not collapsed; the `/` shortcut retains its modifier and editable
element guards; a scrollable region is not unnamed). It deliberately performs
no DOM parsing, browser launch, network request, build, or test execution as
part of this draft.

Narrow command to run later from the repository root:

```sh
python3 tests/luna_05b_web_accessible_states.py
```

Native/public CLI dependency: not applicable to this static fixture. Actual
browser and assistive-technology behavior remains pending the existing
Playwright/Chromium acceptance path; this source contract does not claim it.
