# Bounded collections through cx.core

This real source-checkout user project imports `cx.core` from `cxcore@0.5.0`. It fills a StaticVec, checks its full error and lvalue element borrow, then pops after the borrow scope ends. A FIFO Ring<int> is filled, checked, popped and pushed across the physical wrap, then verified in FIFO order. All checked-reference scopes end before mutation. It also consumes both exported cx::error_code overloads; io::error_code remains in its own scope.

```sh
cx add cxcore@0.5.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline
cx run --locked --offline
```

The manifest requests the six-flag C++29 profile and Strict. The first command adds the exact dependency; the lock pins the local source package. This is not a claim that existing public SDKs contain version0.5, and does not exercise concurrency or throwing assignment; the previously accepted focused container tests cover those separate exception rules.
