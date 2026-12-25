"""Standalone contract check for docs/drafts/05A-index-pin-guide.md."""

import json
import re
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

ROOT = Path(__file__).resolve().parents[1]
GUIDE = ROOT / "docs/drafts/05A-index-pin-guide.md"
OPENAPI = ROOT / "cx-index/api/openapi.json"
CURRENT_PACKAGE_REQUEST = "/api/v1/packages?query=fmt&sort=relevance&limit=2"


def explicitly_allowed_current(raw: str) -> bool:
    return raw == CURRENT_PACKAGE_REQUEST


def main() -> None:
    guide = GUIDE.read_text(encoding="utf-8")
    spec = json.loads(OPENAPI.read_text(encoding="utf-8"))
    examples = re.findall(r"^GET (\S+)$", guide, flags=re.MULTILINE)
    assert examples, "guide must contain literal GET examples"
    assert "# intentionally-current-s2 (only current request; historical requests remain pinned)\nGET " + CURRENT_PACKAGE_REQUEST in guide
    historical = []
    for raw in examples:
        parsed = urlsplit(raw)
        path = parsed.path.removeprefix("/api/v1")
        match = next((key for key in spec["paths"] if re.fullmatch(re.sub(r"\{[^}]+\}", r"[^/]+", key), path)), None)
        assert match is not None, f"not an OpenAPI GET path: {path}"
        allowed = {p["name"] for p in spec["paths"][match]["get"].get("parameters", []) if p["in"] == "query"}
        actual = set(parse_qs(parsed.query, keep_blank_values=True))
        assert actual <= allowed, f"unknown query parameter(s): {actual - allowed}"
        is_historical = "snapshot" in actual
        if path in {"/snapshots", "/packages"} or path.endswith("/versions"):
            allowed_current = explicitly_allowed_current(raw)
            assert is_historical or raw == "/api/v1/snapshots?limit=25" or allowed_current, \
                f"historical example must pin snapshot: {raw}"
            historical.append(raw)
    assert historical, "guide must include historical snapshot examples"

    recipe = {
        "first": next(raw for raw in examples if "snapshot=S1" in raw and "cursor=" not in raw),
        "continuation": next(raw for raw in examples if "snapshot=S1" in raw and "cursor=" in raw),
        "unpinned": next(raw for raw in examples if raw.startswith("/api/v1/packages?query=fmt")),
    }
    parsed_recipe = {label: parse_qs(urlsplit(raw).query, keep_blank_values=True) for label, raw in recipe.items()}
    assert parsed_recipe["first"] == {"snapshot": ["S1"], "query": ["fmt"], "sort": ["relevance"], "limit": ["2"]}
    assert parsed_recipe["continuation"]["cursor"] == ["<S1_CURSOR>"]
    assert {k: v for k, v in parsed_recipe["continuation"].items() if k != "cursor"} == parsed_recipe["first"]
    assert parsed_recipe["unpinned"] == {"query": ["fmt"], "sort": ["relevance"], "limit": ["2"]}

    # Deliberate negative control: an unlabelled current-looking package request is historical
    # by default and must not bypass the explicit snapshot pin.
    accidental = "/api/v1/packages?query=other&sort=relevance&limit=2"
    assert "snapshot" not in parse_qs(urlsplit(accidental).query)
    assert not explicitly_allowed_current(accidental)

    # Deliberate negative control: this invented query name must not be accepted.
    negative = "/api/v1/packages/<PACKAGE_ID>?snapshot=<SNAPSHOT_ID>&bogus=<VALUE>"
    allowed = {p["name"] for p in spec["paths"]["/packages/{packageId}"]["get"]["parameters"] if p["in"] == "query"}
    assert set(parse_qs(urlsplit(negative).query)) - allowed == {"bogus"}


if __name__ == "__main__":
    main()
