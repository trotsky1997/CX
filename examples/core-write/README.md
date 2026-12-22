# Model-backed UTF-8 writing through modules

This C++29 Strict example imports `cx.fs` from `cxcore-fs@0.3.0` together with
`cx.core.model` from bridge 0.4.0, sharing a single Core 0.8.0. It does not
textually include Core, Model, or FS and does not import the standard module.

The fixture supplies a real hard-link alias before the program runs. The
program opens both paths simultaneously and requires their `FileIdentity`
values to match, while another live file must have a different identity.
It uses `write_text` to write the model-produced owning Text's 12 exact bytes
of `A`, NUL, `小`, `满`, and `🚀` without an intermediate copy; queries identity
before/after write and close; reads text through the already-open alias; and
copies the file to a Buffer through `transfer` with three-byte scratch storage.
Model schema and invalid-path error checks remain part of the program. A
three-byte SpanWriter additionally checks the typed confirmed-prefix failure
when the endpoint has no more space.

`tests/core_write_package.py` performs four ordinary offline CX calls:

```sh
cx add cxcore-fs@0.3.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline
cx run --locked --offline
```

Between build and run, that maintenance fixture exclusively creates
`.cx/core-write-小满.bin` and a hard link named
`.cx/core-write-alias.bin` in its new, owned project. This setup uses
Python's host filesystem API for test data; it is not a library or application
runtime dependency. To run the source directly, prepare these two names as
hard links using your platform's tools in an **owned copy of this example**
after `cx build`. Refuse existing fixture names rather than replacing files.
The program deliberately truncates only the fixed primary and
`.cx/core-write-other.bin`; all files remain under this project's `.cx`.

Identity describes simultaneously open resources. It is not a content hash,
durable path token, cross-reboot identifier, or containment guarantee. Stdio
flush does not establish disk durability. The out-of-line backend carries the
native metadata headers; the module interface exposes no raw FILE/OS handles.
