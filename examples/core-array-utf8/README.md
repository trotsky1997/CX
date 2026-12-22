# Bounded UTF-8 arrays through cx.core

This C++29 Strict module project consumes cxcore0.6. Direct `"a\0b"` reaches TextView and Text as three bytes, while Path reports embedded_nul at byte1. A nonterminated two-char array is copied using its bound, and the empty literal remains empty.

```sh
cx add cxcore@0.6.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline
cx run --locked --offline
```

Arrays lose at most one final NUL, never all trailing NULs. TextView borrows lvalue arrays/literals and rejects direct rvalue arrays. Text/Path copy their bounded input. Erasing a bound to const char* retains the pre-existing C-string behavior; callers needing explicit binary length must supply string_view(pointer,length) or Bytes. This local source-package example does not update already released SDKs.
