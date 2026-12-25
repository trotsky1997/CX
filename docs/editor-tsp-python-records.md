# Explicit local Python types in CXLSP and TSP

The ordinary editor service accepts a `cx-python-type-records/1` provider input through `--facts`, `cx/updateFacts`, or the explicit CXLSP request `cx/updatePythonTypeRecords`. This is an input container for types supplied by a local provider. It does not infer types from Python source or run Python.

`typeServer/getComputedType`, `typeServer/getDeclaredType`, and `typeServer/getExpectedType` return the existing TSP `Type` union. The method names and type discriminators follow the [Pylance Type Server Protocol](https://github.com/microsoft/pylance-release/blob/main/docs/tsp/type-server-protocol.md). The provider input does not introduce another wire type protocol.

For example, this report describes an exact frozen buffer and an explicitly supplied unknown type:

```json
{
  "format": "cx-python-type-records/1",
  "provider": "my-local-python-provider",
  "snapshot": 17,
  "documents": {
    "file:///workspace/example.py": {
      "version": 4,
      "sourceText": "value = None\n",
      "typeRecords": [
        {"id": 1, "kind": 0, "flags": 0, "name": "unknown"}
      ],
      "observations": [
        {
          "range": {
            "start": {"line": 0, "character": 0},
            "end": {"line": 0, "character": 5}
          },
          "computed": 1,
          "declared": null,
          "expected": null
        }
      ],
      "searchPaths": ["/workspace"]
    }
  }
}
```

Replace the URI, absolute search directory and exact buffer with the actual local provider binding. On Windows, a file URI uses a drive, for example `file:///C:/work/example.py`; the search directory can be `C:/work`.

An observation field accepts a record ID, a complete supplied TSP Type object, or `null`. IDs belong to the containing document in this report. A numeric TypeReference record has `kind: 9` and `typeReferenceId`; the referenced concrete definition must be available in that document's table or its nested records. Missing references and reference-only cycles produce a provider error when queried. Record tables contain at most 8192 rows; graph traversal is bounded.

Each response expands the first needed concrete definition and keeps subsequent references within that owning response graph. IDs are remapped into separate document spaces for the current snapshot. Clients must discard their identity assumptions after a snapshot change. Identically numbered records in another document are never borrowed to satisfy a missing definition. Synthesized stubs remain supplied text and are never executed.

The range is an exact zero-based UTF-16 range in `sourceText`. An open document must match the version and complete text. `cx/updatePythonTypeRecords` uses the same current-document import contract as the existing compiler-fact import:

```json
{
  "jsonrpc": "2.0",
  "id": 10,
  "method": "cx/updatePythonTypeRecords",
  "params": {
    "snapshot": 17,
    "documents": {
      "file:///workspace/example.py": {"version": 4, "text": "value = None\n"}
    },
    "report": {
      "format": "cx-python-type-records/1",
      "provider": "my-local-provider",
      "documents": {
        "file:///workspace/example.py": {
          "version": 4,
          "sourceText": "value = None\n",
          "typeRecords": [{"id": 1, "kind": 0, "flags": 0, "name": "unknown"}],
          "observations": [{
            "range": {"start": {"line": 0, "character": 0}, "end": {"line": 0, "character": 5}},
            "computed": 1
          }]
        }
      }
    }
  }
}
```

A successful import advances the existing session snapshot once and returns that snapshot. Queries use the returned value. `cx/typeSnapshot` and its existing acquire/get/release handle store return owning graphs too; text, version, selected-context or snapshot changes retain the existing invalidation behavior.

The offline command consumes the same report without opening or executing the described Python module:

```text
cx ide protocol query --kind tsp --root C:/work --facts python-facts.json --method typeServer/getComputedType --from query.json
cx ide protocol serve --kind tsp --root C:/work --facts python-facts.json
cx ide lsp --provider cxlsp --root C:/work --facts python-facts.json
```

The first two commands can query the explicitly frozen report directly. For an interactive CXLSP session, open documents and import a report bound to the session's current snapshot; document notifications change that snapshot.

## Local imports

`typeServer/getPythonSearchPaths` preserves explicitly supplied `pythonSearchPaths` facts. CXLSP also accepts `initializationOptions.python.searchPaths` or the corresponding ordinary configuration setting. Configuration directories may be workspace-relative; provider report `searchPaths` values are absolute local directories or local file URIs. No Python installation, virtual environment, `sys.path`, registry or environment-variable search is performed.

`typeServer/resolveImport` preserves explicit provider import mappings first. Otherwise it searches those explicit directories, in order, for regular packages (`__init__.pyi`, then `__init__.py`) and modules (`.pyi`, then `.py`). Intermediate components require package initializers. Relative imports use the source document's containing package and remain inside the configured root. It reads file metadata to select a real local path and returns its file URI, without loading or executing module text. Missing modules return `null`.

This first path does not implement namespace packages, zip files, interpreter import hooks, implicit site-packages discovery or inference for newly discovered files. Filesystem discovery supplies module locations; only explicitly supplied type observations supply types.

The unit and CLI test sources cover real imports, exact-buffer rejection, UTF-16 ranges after a supplementary character, recursive and repeated references, document-local identity, missing definitions, snapshot handles, stub precedence and relative package lookup. They have not been compiled or executed in this source-only delivery.
