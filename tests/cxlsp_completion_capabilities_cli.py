#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Standalone normalized provider completion capability contract.

Usage: cxlsp_completion_capabilities_cli.py CXLSP_EXECUTABLE FIXTURE_DIRECTORY
"""
import json
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time

from cxlsp_semantic_parity_cli import read_frame


def exercise(executable, directory, mode, completion_item):
    directory.mkdir(parents=True, exist_ok=True)
    process = subprocess.Popen(
        [executable, "--root", str(directory), "--stdio"], cwd=directory,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    responses = queue.Queue()
    events = []
    lock = threading.Lock()
    expected_requests = []

    def record(direction, message):
        with lock:
            events.append({"direction": direction, "message": message})

    def reader():
        try:
            while True:
                message = read_frame(process.stdout)
                record("received", message)
                responses.put(message)
        except BaseException as error:
            responses.put(error)

    reader_thread = threading.Thread(target=reader, daemon=True)
    reader_thread.start()
    next_id = 0

    def send(method, params=None, identity=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if identity is not None:
            message["id"] = identity
        record("sent", message)
        body = json.dumps(message).encode("utf-8")
        process.stdin.write(b"Content-Length: " + str(len(body)).encode("ascii") +
                            b"\r\n\r\n" + body)
        process.stdin.flush()

    def request(method, params=None, error=None):
        nonlocal next_id
        next_id += 1
        send(method, params, next_id)
        deadline = time.monotonic() + 15
        while True:
            message = responses.get(timeout=max(0, deadline - time.monotonic()))
            if isinstance(message, BaseException):
                raise message
            if message.get("id") == next_id and "method" not in message:
                if error is not None:
                    assert message.get("error", {}).get("code") == error, message
                    expected_requests.append((next_id, method, params, "error", message["error"]))
                    return message["error"]
                assert "error" not in message, message
                expected_requests.append((next_id, method, params, "result", message["result"]))
                return message["result"]
            if time.monotonic() >= deadline:
                raise TimeoutError("waiting for completion response")

    try:
        supports_commit = completion_item.get("commitCharactersSupport") is True
        supports_snippets = completion_item.get("snippetSupport") is True
        supports_preselect = completion_item.get("preselectSupport") is True
        formats = completion_item.get("documentationFormat", [])
        formats = formats if isinstance(formats, list) else []
        supports_plaintext = "plaintext" in formats
        supports_markdown = "markdown" in formats
        supported_modes = completion_item.get("insertTextModeSupport", {})
        supported_modes = supported_modes.get("valueSet", []) if isinstance(supported_modes, dict) else []
        supported_modes = {v for v in supported_modes if type(v) is int} if isinstance(supported_modes, list) else set()
        capabilities = {"textDocument": {"completion": {"completionItem": completion_item,
                                                         "insertTextMode": 2}}}
        initialized = request("initialize", {"rootUri": directory.as_uri(),
                                             "capabilities": capabilities})
        assert initialized["capabilities"]["completionProvider"]["resolveProvider"] is True
        send("initialized", {})
        uri = (directory / "completion.cpp").as_uri()
        text = "int fixture() { item; }\n"
        start = text.index("item")

        def pos(character):
            return {"line": 0, "character": character}

        insert_range = {"start": pos(start), "end": pos(start + 2)}
        replace_range = {"start": pos(start), "end": pos(start + 4)}
        send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})
        provider = "completion-capability-fixture"
        call_details = {"detail": "(int)", "description": "fixture::library"}
        workspace_details = {"description": "workspace fixture"}
        call_doc = {"kind": "markdown", "value": "**typed** `T`"}
        workspace_doc = {"kind": "plaintext", "value": "plain <T>\nnext"}
        expected_workspace_doc = workspace_doc if supports_plaintext else workspace_doc["value"]
        literal = "itemWorkspace(\n\tvalue\n)"
        block = "itemBlock({\n    value\n})"
        call = {"name": "itemCall", "kind": 12, "range": replace_range,
                "identity": {"provider": provider, "id": "call"}, "deprecated": True,
                "completion": {"label": "itemCall", "detail": "explicit call detail",
                               "labelDetails": call_details, "documentation": call_doc,
                               "commitCharacters": [".", "(", ";", "é", "::", "𝕋", "", False, "."],
                               "insertTextMode": 2, "preselect": False,
                               "call": {"parameters": [{"name": "value"}]}}}
        workspace = {"name": "itemWorkspace", "kind": 12,
                     "identity": {"provider": provider, "id": "workspace"},
                     "deprecated": True,
                     "textDocument": {"uri": uri, "version": 7},
                     "completion": {"label": "itemWorkspace",
                                    "labelDetails": workspace_details, "documentation": workspace_doc,
                                    "commitCharacters": [], "insertTextMode": 1, "preselect": True,
                                    "insertText": literal}}
        facts = {"format": "cx-editor-facts/1", "provider": provider, "language": "cpp",
                 "documents": {uri: {"version": 7, "sourceText": text,
                                     "language": "cpp", "symbols": [call],
                                     "completions": [{"symbolId": "direct", "label": "itemDirect",
                                                      "commitCharacters": ".", "insertTextMode": 2.0, "preselect": 1,
                                                      "documentation": "legacy string"},
                                                     {"symbolId": "block", "label": "itemBlock",
                                                      "insertText": block, "insertTextMode": 2, "preselect": True,
                                                      "documentation": {"kind": "markdown", "value": True}},
                                                     {"symbolId": "unhinted", "label": "itemUnhinted",
                                                      "documentation": {"kind": "html", "value": "text"}}]}},
                 "workspaceCompletions": [workspace]}
        explicit_plain = "itemExplicitPlain${literal}"
        supplied_snippet = "itemSuppliedSnippet(${1:value})$0"
        bad_fallback_snippet = "itemBadFallback(${1:value})$0"
        call_metadata = {"parameters": [{"name": "value"}]}
        # Structured semantic rows; raw fallback is intentionally separate.
        facts["documents"][uri]["completions"].extend([
            {"symbolId": "explicit-plain", "label": "itemExplicitPlain",
             "call": call_metadata, "insertTextFormat": 1, "insertText": explicit_plain},
            {"symbolId": "supplied-snippet", "label": "itemSuppliedSnippet",
             "call": call_metadata, "insertTextFormat": 2, "insertText": supplied_snippet,
             "plainText": "itemSuppliedSnippet"},
            {"symbolId": "float-format", "label": "itemFloatFormat",
             "call": call_metadata, "insertTextFormat": 2.0},
            {"symbolId": "unknown-format", "label": "itemUnknownFormat",
             "call": call_metadata, "insertTextFormat": 3},
            {"symbolId": "bad-fallback", "label": "itemBadFallback",
             "call": call_metadata, "insertTextFormat": 2, "insertText": bad_fallback_snippet,
             "plainText": "bad\0text"},
        ])
        accepted = request("cx/updateFacts", {"facts": facts})
        assert accepted["accepted"] is True and accepted["provider"] == provider
        params = {"textDocument": {"uri": uri}, "position": pos(start + 2)}
        result = request("textDocument/completion", params)
        for name, source, details in (("itemCall", "document-symbol", call_details),
                                      ("itemWorkspace", "workspace", workspace_details)):
            matching = [item for item in result["items"] if item.get("label") == name and
                        item.get("data", {}).get("completionSource") == source and
                        item.get("data", {}).get("provider") == provider]
            assert len(matching) == 1, result
            item = matching[0]
            assert item["data"]["uri"] == uri and item["data"]["version"] == 7, item
            assert item["data"]["identity"]["id"] == ("call" if name == "itemCall" else "workspace")
            if supports_commit:
                expected_chars = [".", "(", ";", "é"] if name == "itemCall" else []
                assert item["commitCharacters"] == expected_chars, item
            else:
                assert "commitCharacters" not in item, item
            if supports_preselect:
                assert item["preselect"] is (name != "itemCall"), item
            else:
                assert "preselect" not in item, item
            expected_mode = 2 if name == "itemCall" else 1
            if expected_mode in supported_modes:
                assert type(item["insertTextMode"]) is int and item["insertTextMode"] == expected_mode, item
            else:
                assert "insertTextMode" not in item, item
            if mode == "modern":
                expected = "itemCall(${1:value})$0" if name == "itemCall" else literal
                assert item["textEdit"] == {"newText": expected, "insert": insert_range,
                                            "replace": replace_range}, item
                assert item["insertTextFormat"] == (2 if name == "itemCall" else 1), item
                assert item["labelDetails"] == details and item["tags"] == [1], item
                assert "deprecated" not in item, item
                if name == "itemCall":
                    assert "detail" not in item and "documentation" not in item, item
                    resolved = request("completionItem/resolve", item)
                    assert resolved["detail"] == "explicit call detail", resolved
                    if supports_markdown:
                        assert resolved["documentation"] == call_doc, resolved
                    else:
                        assert "documentation" not in resolved, resolved
                    for field in ("textEdit", "insertTextFormat", "labelDetails", "tags", "data"):
                        assert resolved[field] == item[field], resolved
                    if supports_commit:
                        assert resolved["commitCharacters"] == item["commitCharacters"], resolved
                    else:
                        assert "commitCharacters" not in resolved, resolved
                    assert resolved.get("insertTextMode") == item.get("insertTextMode"), resolved
                    assert ("insertTextMode" in resolved) == (2 in supported_modes), resolved
                    if supports_preselect:
                        assert resolved["preselect"] is False, resolved
                    else:
                        assert "preselect" not in resolved, resolved
                    deferred = item
                else:
                    assert "documentation" not in item, item
                    workspace_resolved = request("completionItem/resolve", item)
                    assert workspace_resolved["documentation"] == expected_workspace_doc, workspace_resolved
                    for field in ("textEdit", "labelDetails", "tags", "data", "preselect", "insertTextMode", "commitCharacters"):
                        assert workspace_resolved.get(field) == item.get(field), workspace_resolved
            else:
                expected_text = ("itemCall(${1:value})$0" if supports_snippets else name) if name == "itemCall" else literal
                assert item["textEdit"] == {"range": replace_range, "newText": expected_text}, item
                assert item["insertTextFormat"] == (2 if supports_snippets and name == "itemCall" else 1), item
                assert "labelDetails" not in item and "tags" not in item, item
                if mode == "legacy":
                    assert item["deprecated"] is True, item
                else:
                    assert "deprecated" not in item, item
                if name == "itemCall":
                    assert item["detail"] == "explicit call detail", item
                    if supports_markdown:
                        assert item["documentation"] == call_doc, item
                    else:
                        assert "documentation" not in item, item
                else:
                    assert item["documentation"] == expected_workspace_doc, item
        direct = [item for item in result["items"] if item.get("label") == "itemDirect" and
                  item.get("data", {}).get("completionSource") == "document-completion" and
                  item.get("data", {}).get("provider") == provider]
        assert len(direct) == 1 and "commitCharacters" not in direct[0], result
        assert direct[0]["data"]["identity"]["id"] == "direct", direct
        assert "insertTextMode" not in direct[0], direct
        assert "preselect" not in direct[0], direct
        if mode == "modern":
            assert "documentation" not in direct[0], direct
            direct_resolved = request("completionItem/resolve", direct[0])
            assert direct_resolved["documentation"] == "legacy string", direct_resolved
            assert direct_resolved["textEdit"] == direct[0]["textEdit"], direct_resolved
        else:
            assert direct[0]["documentation"] == "legacy string", direct
        blocks = [item for item in result["items"] if item.get("label") == "itemBlock" and
                  item.get("data", {}).get("completionSource") == "document-completion" and
                  item.get("data", {}).get("provider") == provider]
        assert len(blocks) == 1, result
        assert blocks[0]["data"]["identity"]["id"] == "block", blocks
        assert "documentation" not in blocks[0], blocks
        assert blocks[0]["textEdit"] == (
            {"newText": block, "insert": insert_range, "replace": replace_range}
            if mode == "modern" else {"newText": block, "range": replace_range}), blocks
        if supports_preselect:
            assert blocks[0]["preselect"] is True, blocks
        else:
            assert "preselect" not in blocks[0], blocks
        unhinted = [item for item in result["items"] if item.get("label") == "itemUnhinted" and
                    item.get("data", {}).get("completionSource") == "document-completion" and
                    item.get("data", {}).get("provider") == provider]
        assert len(unhinted) == 1 and "preselect" not in unhinted[0], result
        assert unhinted[0]["data"]["identity"]["id"] == "unhinted", unhinted
        assert "documentation" not in unhinted[0], unhinted
        # No server-side selected winner or ordering change from multiple hints.
        provider_ids = [item["data"]["identity"]["id"] for item in result["items"]
                        if item.get("data", {}).get("provider") == provider and
                        item.get("data", {}).get("completionSource") in
                        ("workspace", "document-symbol", "document-completion")]
        expected_ids = ["workspace", "call", "direct", "block", "unhinted", "explicit-plain", "supplied-snippet"]
        if supports_snippets:
            expected_ids.append("bad-fallback")
        assert provider_ids == expected_ids, provider_ids

        def semantic_item(identifier):
            matching = [item for item in result["items"] if item.get("data", {}).get("provider") == provider and
                        item.get("data", {}).get("completionSource") == "document-completion" and
                        item.get("data", {}).get("identity", {}).get("id") == identifier]
            assert len(matching) == 1, matching
            return matching[0]

        def exact_edit(item, fmt, new_text):
            assert type(item["insertTextFormat"]) is int and item["insertTextFormat"] == fmt, item
            expected_edit = {"newText": new_text, "insert": insert_range, "replace": replace_range} if mode == "modern" else {"newText": new_text, "range": replace_range}
            assert item["textEdit"] == expected_edit, item

        exact_edit(semantic_item("explicit-plain"), 1, explicit_plain)
        exact_edit(semantic_item("supplied-snippet"), 2 if supports_snippets else 1,
                   supplied_snippet if supports_snippets else "itemSuppliedSnippet")
        if supports_snippets:
            exact_edit(semantic_item("bad-fallback"), 2, bad_fallback_snippet)
        else:
            assert "bad-fallback" not in provider_ids, provider_ids
        assert "float-format" not in provider_ids and "unknown-format" not in provider_ids, provider_ids
        if 2 in supported_modes:
            assert type(blocks[0]["insertTextMode"]) is int and blocks[0]["insertTextMode"] == 2, blocks
        else:
            assert "insertTextMode" not in blocks[0], blocks
        if mode == "modern":
            send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                "contentChanges": [{"text": text.replace("item", "other")}]})
            request("completionItem/resolve", deferred, error=-32801)
        assert request("shutdown") is None
        send("exit")
        assert process.wait(timeout=15) == 0
        reader_thread.join(timeout=2)
        with lock:
            observed = list(events)
        for identifier, method, params, field, response in expected_requests:
            sent = [e["message"] for e in observed if e["direction"] == "sent" and
                    e["message"].get("id") == identifier]
            received = [e["message"] for e in observed if e["direction"] == "received" and
                        e["message"].get("id") == identifier and "method" not in e["message"]]
            assert len(sent) == len(received) == 1, (sent, received)
            assert sent[0]["method"] == method and sent[0].get("params") == params, sent
            assert received[0][field] == response, received
        assert [entry[1] for entry in expected_requests].count("textDocument/completion") == 1
        assert [entry[1] for entry in expected_requests].count("initialize") == 1
        assert [entry[1] for entry in expected_requests].count("completionItem/resolve") == (4 if mode == "modern" else 0)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        process.stdin.close()
        process.stdout.close()
        reader_thread.join(timeout=2)
        with lock:
            (directory / "protocol.jsonl").write_text(
                "".join(json.dumps(e, ensure_ascii=False) + "\n" for e in events),
                encoding="utf-8")


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    executable = str(Path(sys.argv[1]).resolve())
    directory = Path(sys.argv[2]).resolve()
    modern = {"snippetSupport": True, "insertReplaceSupport": True,
              "labelDetailsSupport": True, "tagSupport": {"valueSet": [1]},
              "commitCharactersSupport": True,
              "insertTextModeSupport": {"valueSet": [1, 2]},
              "preselectSupport": True,
              "documentationFormat": ["markdown", "plaintext"],
              "resolveSupport": {"properties": ["detail", "commitCharacters", "insertTextMode", "preselect", "documentation", "insertTextFormat"]}}
    for mode, capabilities in (("modern", modern),
                               ("legacy", {"deprecatedSupport": True}),
                               ("default", {}),
                               ("commit-only", {"commitCharactersSupport": True}),
                               ("declined", {"commitCharactersSupport": False}),
                               ("nonboolean", {"commitCharactersSupport": "true"}),
                               ("indent-as-is", {"insertTextModeSupport": {"valueSet": [1]}}),
                               ("indent-adjust", {"insertTextModeSupport": {"valueSet": [2]}}),
                               ("indent-invalid", {"insertTextModeSupport": {"valueSet": [1.0, 2.0, True, "2"]}}),
                               ("preselect-only", {"preselectSupport": True}),
                               ("preselect-false", {"preselectSupport": False}),
                               ("preselect-invalid", {"preselectSupport": "true"}),
                               ("docs-plaintext", {"documentationFormat": ["plaintext"]}),
                               ("docs-markdown", {"documentationFormat": ["markdown"]}),
                               ("docs-invalid", {"documentationFormat": "markdown"}),
                               ("snippet-only", {"snippetSupport": True}),
                               ("snippet-false", {"snippetSupport": False}),
                               ("snippet-invalid", {"snippetSupport": "true"})):
        exercise(executable, directory / mode, mode, capabilities)
    print("CXLSP completion capabilities and actual protocol traces PASS")


if __name__ == "__main__":
    main()
