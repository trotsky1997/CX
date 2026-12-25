#!/usr/bin/env python3
"""Source-level contract for the existing CX Index web accessibility states.

Dependency-free and intentionally not a browser acceptance test.
"""

from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
HTML = (ROOT / "cx-index/web/index.html").read_text(encoding="utf-8")
APP = (ROOT / "cx-index/web/app.mjs").read_text(encoding="utf-8")


def require(source: str, fragment: str) -> None:
    assert fragment in source, f"missing source contract: {fragment!r}"


def reject(source: str, fragment: str) -> None:
    assert fragment not in source, f"negative control matched: {fragment!r}"


def main() -> None:
    # Positive control: reader-visible states and semantics are present.
    for fragment in (
        '<a class="skip" href="#main">Skip to content</a>',
        'id="coverage"',
        'id="empty-state"',
        'id="error-state"',
        'id="error-state" class="state error" hidden role="alert"',
        'id="result-count" role="status" aria-live="polite"',
        'id="reset-empty"',
        'id="reset-error"',
        '<noscript>',
    ):
        require(HTML, fragment)

    for fragment in (
        'result.kind!=="results"',
        'result.kind!=="empty"',
        'result.kind!=="error"',
        'modeOf(location.search)==="fixture"&&event.key==="/"&&!event.ctrlKey&&!event.metaKey&&!event.altKey',
        '!["INPUT","TEXTAREA","SELECT"].includes(document.activeElement?.tagName)&&!document.activeElement?.isContentEditable',
        'event.preventDefault();$("top-q").focus()',
        '$("result-heading").focus()',
        'alt.setAttribute("role","region")',
        'aria-label",title.textContent+" table (scrollable)"',
    ):
        require(APP, fragment)

    # Negative controls: these regressions must not be represented by the source.
    reject(HTML, 'id="empty-state" class="state error"')
    reject(HTML, 'id="error-state" class="state" hidden')
    reject(APP, 'event.key=="/"&&event.ctrlKey')
    reject(APP, 'event.key==="/"&&!event.ctrlKey&&!event.metaKey&&!event.altKey){')
    reject(APP, 'alt.setAttribute("role","region");alt.setAttribute("aria-label","")')

    print("Observed accessible_states=empty+error+partial keyboard_slash=1 focus_transfer=1 named_scroll_region=1 negative_controls=5")


if __name__ == "__main__":
    main()
