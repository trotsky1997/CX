#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone explicit source-bound links and local lexical fallback.

No target is opened/launched by this fixture; only protocol results are
checked. Source-ready until the new CXLSP is linked.
"""
import argparse
from copy import deepcopy
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = "/*😀*/ link\n"
LEXICAL = '#include "header.hpp"\n'


def pos(line, character):
    return {"line": line, "character": character}


def span(line, start, end):
    return {"start": pos(line, start), "end": pos(line, end)}


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "links.cpp"
    eager = root / "eager.hpp"
    header = root / "header.hpp"
    source.write_text(SOURCE, encoding="utf-8")
    eager.write_text("// eager target\n", encoding="utf-8")
    header.write_text("// lexical/deferred target\n", encoding="utf-8")
    uri = source.as_uri()
    eager_uri, header_uri = eager.as_uri(), header.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    requests, resolves, imports = [], [], []
    try:
        init_params = {"rootUri": root.as_uri(), "capabilities": {}}
        initialized = client.request("initialize", init_params)
        assert initialized["capabilities"]["documentLinkProvider"]["resolveProvider"] is True, initialized
        client.send("initialized", {})
        for name, version, text in ((uri, 3, SOURCE), (header_uri, 1, header.read_text(encoding="utf-8"))):
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": name, "version": version, "languageId": "cpp", "text": text}})

        def import_facts(source_text):
            current = client.request("typeServer/getSnapshot")
            document = {"version": 3, "language": "cpp",
                        "links": [{"range": span(0, 7, 11), "target": eager_uri},
                                  {"range": span(0, 7, 11), "targetKey": "known"}],
                        "linkTargets": {"known": header_uri}}
            if source_text is not None:
                document["sourceText"] = source_text
            facts = {"format": "cx-editor-facts/1", "provider": "document-link-fixture",
                     "snapshot": current, "documents": {uri: document}}
            params = {"facts": facts}
            accepted = client.request("cx/updateFacts", params)
            assert accepted["accepted"] is True and accepted["snapshot"] > current, accepted
            imports.append((params, accepted))
            return accepted["snapshot"]

        def query(version=None, error=None):
            text_doc = {"uri": uri}
            if version is not None:
                text_doc["version"] = version
            params = {"textDocument": text_doc}
            result = client.request("textDocument/documentLink", params, expected_error=error)
            requests.append((params, error if error is not None else result))
            return result

        def resolve(item, error=None):
            result = client.request("documentLink/resolve", item, expected_error=error)
            resolves.append((item, error if error is not None else result))
            return result

        snapshot = import_facts(SOURCE)
        rows = query(3)
        assert len(rows) == 2, rows
        for index, row in enumerate(rows):
            assert row["range"] == span(0, 7, 11), row
            assert row["data"] == {"provider": "cxlsp-explicit-link", "uri": uri,
                                    "version": 3, "snapshot": snapshot, "index": index}, row
        assert rows[0]["target"] == eager_uri and "target" not in rows[1], rows
        assert resolve(rows[0]) == rows[0]
        assert resolve(rows[1]) == {**rows[1], "target": header_uri}
        query(3.0, error=-32802)
        for field, value in (("version", 3.0), ("snapshot", float(snapshot))):
            invalid = deepcopy(rows[1])
            invalid["data"][field] = value
            resolve(invalid, error=-32802)

        # Normal public ingestion stamps a current generation; missing or
        # different source text alone must not authorize explicit links.
        for source_text in (None, "/*😀*/ else\n"):
            import_facts(source_text)
            assert query() == []
            resolve(rows[1], error=-32802)
        snapshot = import_facts(SOURCE)
        rebound = query()
        assert rebound[1]["data"]["snapshot"] == snapshot, rebound
        assert resolve(rebound[1])["target"] == header_uri
        # Real current source change, with no fresh explicit report.
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 4},
                    "contentChanges": [{"text": LEXICAL}]})
        resolve(rebound[1], error=-32802)
        lexical_rows = query(4)
        assert len(lexical_rows) == 1, lexical_rows
        lexical = lexical_rows[0]
        assert lexical["target"] == header_uri and lexical["range"] == span(0, 9, 21), lexical
        assert lexical["data"]["provider"] == "cxlsp-source" and lexical["data"]["version"] == 4, lexical
        assert resolve(lexical) == lexical
        malformed = deepcopy(lexical)
        malformed["data"]["version"] = 4.0
        resolve(malformed, error=-32802)
        assert source.read_text(encoding="utf-8") == SOURCE
        client.assert_trace([(init_params, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateFacts")
        client.assert_trace(requests, "textDocument/documentLink")
        client.assert_trace(resolves, "documentLink/resolve")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP documentLink exact source binding, resolve and protocol trace PASS")


if __name__ == "__main__":
    main()
