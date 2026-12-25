#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Standalone workspace diagnostics: actual bounded progress and cache.

Source-ready until the fresh standalone includes determinate begin.
Cancellation is explicitly before dispatch, not concurrent streaming.
"""
import argparse
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient

METHOD = "workspace/diagnostic"
N = 33  # One whole default batch of 32 and one trailing report.


def previous_ids(rows):
    return [{"uri": row["uri"], "value": row["resultId"]} for row in rows]


def index(rows):
    by_uri = {row["uri"]: row for row in rows}
    assert len(by_uri) == len(rows), rows
    return by_uri


def exercise(executable, root):
    root.mkdir(parents=True, exist_ok=True)
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    expected_requests = []
    uris = []
    try:
        initialize_params = {"rootUri": root.as_uri(), "capabilities": {
            "workspace": {"diagnostics": {"refreshSupport": False}}}}
        initialized = client.request("initialize", initialize_params)
        assert initialized["capabilities"]["diagnosticProvider"]["workspaceDiagnostics"] is True
        client.send("initialized", {})
        for i in range(N):
            path = root / f"file{i:02}.cpp"
            body = f"int item_{i};\n"
            path.write_text(body, encoding="utf-8")
            uri = path.as_uri()
            uris.append(uri)
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": uri, "languageId": "cpp", "version": 1, "text": body}})

        def request(previous, tag=None, cancel_before=False):
            params = {"previousResultIds": previous, "identifier": "cxlsp"}
            if tag is not None:
                params.update(workDoneToken=f"{tag}-work", partialResultToken=f"{tag}-partial")
            request_id = client.sequence + 1
            if cancel_before:
                client.send("$/cancelRequest", {"id": request_id})
            error = -32800 if cancel_before else None
            response = client.request(METHOD, params, expected_error=error)
            expected_requests.append((params, error if error is not None else response))
            with client.event_lock:
                events = list(client.events)
            progress = [(i, event["message"]["params"]) for i, event in enumerate(events)
                        if event["direction"] == "received" and
                        event["message"].get("method") == "$/progress" and tag is not None and
                        event["message"]["params"]["token"] in (f"{tag}-work", f"{tag}-partial")]
            result_indices = [i for i, event in enumerate(events) if event["direction"] == "received" and
                              event["message"].get("id") == request_id and "method" not in event["message"]]
            assert len(result_indices) == 1, result_indices
            assert all(i < result_indices[0] for i, _ in progress), progress
            if cancel_before:
                assert not progress, progress
                return None
            if tag is None:
                return response["items"]
            assert response == {"items": []}, response
            labels, percentages, sizes, rows = [], [], [], []
            for _, frame in progress:
                value = frame["value"]
                if frame["token"] == f"{tag}-partial":
                    labels.append("partial")
                    sizes.append(len(value["items"]))
                    rows.extend(value["items"])
                else:
                    labels.append(value["kind"])
                    if "percentage" in value:
                        percentages.append(value["percentage"])
            assert labels == ["begin", "partial", "report", "partial", "report", "end"], progress
            assert percentages == [0, 96, 100], progress
            assert sizes == [32, 1] and len(rows) == N, progress
            assert progress[0][1]["value"]["cancellable"] is True, progress
            return rows

        # Actual progress packets contain the full responses, final items
        # are empty, and previous IDs are usable in the next ordinary pull.
        initial = request([], "initial")
        indexed = index(initial)
        assert set(indexed) == set(uris), indexed
        for row in initial:
            assert row["version"] == 1 and row["kind"] == "full" and isinstance(row["items"], list), row
        unchanged = index(request(previous_ids(initial)))
        assert set(unchanged) == set(indexed), unchanged
        for uri, row in unchanged.items():
            assert row["kind"] == "unchanged" and row["resultId"] == indexed[uri]["resultId"], row
            assert "items" not in row, row

        # Close one buffer, cancel the next request *before* sending it,
        # and then retry. The closed clear row must still be available.
        closed = uris[0]
        client.send("textDocument/didClose", {"textDocument": {"uri": closed}})
        request(previous_ids(initial), "pre-cancel", cancel_before=True)
        retry = request(previous_ids(initial), "retry")
        retried = index(retry)
        assert set(retried) == set(uris), retried
        cleared = retried[closed]
        assert cleared["version"] is None and cleared["kind"] == "full" and cleared["items"] == [], cleared
        for uri in uris[1:]:
            assert retried[uri]["version"] == 1 and retried[uri]["kind"] == "full", retried[uri]
        again = index(request(previous_ids(retry)))
        assert set(again) == set(retried), again
        for uri, row in again.items():
            assert row["kind"] == "unchanged" and row["resultId"] == retried[uri]["resultId"], row
            assert "items" not in row, row
        assert again[closed]["version"] is None, again[closed]

        client.assert_trace([(initialize_params, initialized)], "initialize")
        client.assert_trace(expected_requests, METHOD)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP workspace diagnostic bounded progress, pre-cancel and cache trace PASS")


if __name__ == "__main__":
    main()
