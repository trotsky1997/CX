# S32 · Native Core bytes, text, UTF-8, CSV and records

Base formal milestone/0.1.0-m2-s31. Only S32 active. 18A Text/Byte/UTF8/CSV/record, depends S30. Native-first, strict-safe-first, efficiency-first. Genuine bounded byte 0..255 ownership/length/embedded NUL, encoding-neutral text and explicit UTF-8 validation/encoding/decoding, RFC4180 scoped CSV quoting/record parse/serialize and bounded transactional output. Actual native physical byte storage proof and refusal, linear real byte work/size, no hidden allocation or false generic/heap/dynamic Strict claim. S33 Regex and later frozen.

## Six unique deliverables
- [ ] Actual CXC physical typed byte memory extent/offset/width, real typed direct access/range and fail-closed invalid/unproved read/write; unit/instrumentation and draft.
- [ ] Actual public ByteBuffer/ByteText ownership and bounded length, exact bytes and NUL, operations/failure preservation, real native units/instrumentation and draft.
- [ ] Actual public bounded CSV/record decoder/encoder, quote/CRLF escapes, exact linear work, malformed/overflow fail without partial outputs; tests/draft.
- [ ] Actual bounded UTF-8 validation, decode/encode, correct Unicode scalar and malformed/truncation rejection, real byte work and source/tests/draft.
- [ ] Independent actual integrated Native byte/text UTF-8/CSV record workload and precise Strict byte proof/refusal, real work/process audits, source and draft.
- [ ] Dedicated wslc actual shared normal build, compatible actual CXC compiler increment only if needed, integrated actual gates. Record actual actions and timings, preserve cache.

All four gates before release. No GH Actions/manual hashes/cross review/unrelated baseline/backward compatibility. S33+ frozen.
