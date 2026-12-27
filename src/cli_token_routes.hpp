// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace cx::cli {
// Synchronous read-only byte view. Nonempty input requires a live caller-owned
// region of at least size bytes throughout the call. No input pointer is saved.
// A returned PathRoute pointer refers only to immutable static catalog storage.
// Ordinary Native caller contract; arbitrary view provenance is not Strict proof.
struct PathRoute {
    const char* group;
    const char* leaf;
    const char* handler;
    unsigned group_bytes;
    unsigned leaf_bytes;
    unsigned handler_bytes;
};
// Public paths bind to implementation handlers; handler keys are never public commands.
// Sizes are computed from the same literal spelling as the route itself.
#define CX_TOKEN_ROUTE(G,L,H) {G,L,H,sizeof(G)-1,sizeof(L)-1,sizeof(H)-1}
inline constexpr PathRoute paths[] = {
    CX_TOKEN_ROUTE("backend","wasm","wasm"),
    CX_TOKEN_ROUTE("backend","cuda","cuda"),
    CX_TOKEN_ROUTE("project","schema","schema"),
    CX_TOKEN_ROUTE("pkg","search","search"),
    CX_TOKEN_ROUTE("pkg","info","info"),
    CX_TOKEN_ROUTE("registry","manage","registry"),
    CX_TOKEN_ROUTE("registry","index","index"),
    CX_TOKEN_ROUTE("toolchain","show","toolchain"),
    CX_TOKEN_ROUTE("toolchain","list","sdk-list"),
    CX_TOKEN_ROUTE("toolchain","install","sdk-install"),
    CX_TOKEN_ROUTE("toolchain","verify","sdk-verify"),
    CX_TOKEN_ROUTE("toolchain","target","target"),
    CX_TOKEN_ROUTE("toolchain","capabilities","capabilities"),
    CX_TOKEN_ROUTE("toolchain","pin","pin"),
    CX_TOKEN_ROUTE("tool","eval","eval"),
    CX_TOKEN_ROUTE("pkg","publish","publish"),
    CX_TOKEN_ROUTE("project","config","config"),
    CX_TOKEN_ROUTE("project","plan","plan"),
    CX_TOKEN_ROUTE("pkg","tree","tree"),
    CX_TOKEN_ROUTE("pkg","why","why"),
    CX_TOKEN_ROUTE("pkg","fetch","fetch"),
    CX_TOKEN_ROUTE("pkg","pack","pack"),
    CX_TOKEN_ROUTE("inspect","trace","trace"),
    CX_TOKEN_ROUTE("evidence","audit","audit"),
    CX_TOKEN_ROUTE("inspect","safety","safety"),
    CX_TOKEN_ROUTE("inspect","diagnostics","diagnostics"),
    CX_TOKEN_ROUTE("evidence","verify","verify"),
    CX_TOKEN_ROUTE("evidence","compare","compare"),
    CX_TOKEN_ROUTE("evidence","change","change"),
    CX_TOKEN_ROUTE("interop","api","api"),
    CX_TOKEN_ROUTE("dev","watch","dev"),
    CX_TOKEN_ROUTE("dev","debug","debug"),
    CX_TOKEN_ROUTE("dev","profile","profile"),
    CX_TOKEN_ROUTE("evidence","boundary","boundary"),
    CX_TOKEN_ROUTE("evidence","tune","tune"),
    CX_TOKEN_ROUTE("dev","bench","bench"),
    CX_TOKEN_ROUTE("dev","fuzz","fuzz"),
    CX_TOKEN_ROUTE("dev","coverage","coverage"),
    CX_TOKEN_ROUTE("evidence","call","call"),
    CX_TOKEN_ROUTE("evidence","scenario","scenario"),
    CX_TOKEN_ROUTE("inspect","search","ast"),
    CX_TOKEN_ROUTE("project","metadata","metadata"),
    CX_TOKEN_ROUTE("inspect","graph","graph"),
    CX_TOKEN_ROUTE("inspect","ast","inspect"),
    CX_TOKEN_ROUTE("inspect","preprocess","expand"),
    CX_TOKEN_ROUTE("inspect","query","query"),
    CX_TOKEN_ROUTE("inspect","diff","diff"),
    CX_TOKEN_ROUTE("ide","lsp","lsp"),
    CX_TOKEN_ROUTE("inspect","explain","explain"),
    CX_TOKEN_ROUTE("ide","serve","serve"),
    CX_TOKEN_ROUTE("ide","mcp","mcp"),
    CX_TOKEN_ROUTE("ide","dap","dap"),
    CX_TOKEN_ROUTE("ide","tsp","tsp"),
    CX_TOKEN_ROUTE("inspect","analyzer","analyzer"),
    CX_TOKEN_ROUTE("registry","catalog","catalog"),
    CX_TOKEN_ROUTE("backend","msvc","msvc"),
#if defined(CX_WITH_TENSOR)
    CX_TOKEN_ROUTE("tool","tensor","tensor"),
#endif
    CX_TOKEN_ROUTE("interop","cps","cps"),
    CX_TOKEN_ROUTE("interop","capnp","capnp"),
    CX_TOKEN_ROUTE("interop","ipc","ipc"),
    CX_TOKEN_ROUTE("ide","protocol","protocol"),
    CX_TOKEN_ROUTE("project","patterns","patterns"),
    CX_TOKEN_ROUTE("project","generate","generate"),
};
#undef CX_TOKEN_ROUTE
struct TokenName { const char* text; unsigned bytes; };
#define CX_TOKEN_NAME(N) {N,sizeof(N)-1}
inline constexpr TokenName primary[] = {
    CX_TOKEN_NAME("new"),CX_TOKEN_NAME("init"),CX_TOKEN_NAME("add"),CX_TOKEN_NAME("remove"),CX_TOKEN_NAME("update"),CX_TOKEN_NAME("lock"),CX_TOKEN_NAME("sync"),CX_TOKEN_NAME("build"),CX_TOKEN_NAME("check"),CX_TOKEN_NAME("run"),
    CX_TOKEN_NAME("test"),CX_TOKEN_NAME("fmt"),CX_TOKEN_NAME("lint"),CX_TOKEN_NAME("fix"),CX_TOKEN_NAME("doc"),CX_TOKEN_NAME("clean"),CX_TOKEN_NAME("ci"),CX_TOKEN_NAME("doctor"),CX_TOKEN_NAME("repl"),CX_TOKEN_NAME("migrate"),
    CX_TOKEN_NAME("cache"),CX_TOKEN_NAME("remote"),CX_TOKEN_NAME("worker"),CX_TOKEN_NAME("formal")
};
inline constexpr TokenName groups[] = {
    CX_TOKEN_NAME("pkg"),CX_TOKEN_NAME("registry"),CX_TOKEN_NAME("toolchain"),CX_TOKEN_NAME("project"),CX_TOKEN_NAME("inspect"),CX_TOKEN_NAME("dev"),CX_TOKEN_NAME("ide"),CX_TOKEN_NAME("backend"),
    CX_TOKEN_NAME("interop"),CX_TOKEN_NAME("tool"),CX_TOKEN_NAME("evidence")
};

#undef CX_TOKEN_NAME
// Only catalog literals are passed as expected. Compare at most that literal's
// known extent regardless of input size; neither input nor literal is scanned
// for a terminator, and an embedded input NUL is a normal mismatch.
inline bool token_prefix_equal(const char* input, unsigned long long size,
                               const char* expected, unsigned bytes) noexcept {
    if (!input || size < bytes) return false;
    for (unsigned i=0;i<bytes;++i)
        if (input[i]!=expected[i]) return false;
    return true;
}
inline bool token_equal(const char* input, unsigned long long size,
                        const char* expected, unsigned bytes) noexcept {
    return size==bytes && token_prefix_equal(input,size,expected,bytes);
}
inline bool token_is_group(const char* input,unsigned long long size) noexcept {
    for (unsigned i=0;i<sizeof(groups)/sizeof(groups[0]);++i)
        if (token_equal(input,size,groups[i].text,groups[i].bytes)) return true;
    return false;
}
inline bool token_is_primary(const char* input,unsigned long long size) noexcept {
    for (unsigned i=0;i<sizeof(primary)/sizeof(primary[0]);++i)
        if (token_equal(input,size,primary[i].text,primary[i].bytes)) return true;
    return false;
}
inline const PathRoute* token_find_route(const char* group,unsigned long long group_size,
                                        const char* leaf,unsigned long long leaf_size) noexcept {
    for (unsigned i=0;i<sizeof(paths)/sizeof(paths[0]);++i) {
        const PathRoute& p=paths[i];
        if (token_equal(group,group_size,p.group,p.group_bytes) &&
            token_equal(leaf,leaf_size,p.leaf,p.leaf_bytes)) return &p;
    }
    return nullptr;
}
inline const PathRoute* token_find_handler(const char* input,unsigned long long size) noexcept {
    for (unsigned i=0;i<sizeof(paths)/sizeof(paths[0]);++i) {
        const PathRoute& p=paths[i];
        if (token_equal(input,size,p.handler,p.handler_bytes)) return &p;
    }
    return nullptr;
}
inline bool token_group_owns_handler(const char* group,unsigned long long group_size,
                                     const char* handler,unsigned long long handler_size) noexcept {
    for (unsigned i=0;i<sizeof(paths)/sizeof(paths[0]);++i) {
        const PathRoute& p=paths[i];
        if (token_equal(group,group_size,p.group,p.group_bytes) &&
            token_equal(handler,handler_size,p.handler,p.handler_bytes)) return true;
    }
    return false;
}
inline bool token_output_flag(const char* input,unsigned long long size) noexcept {
    return token_equal(input,size,"--json",6) || token_prefix_equal(input,size,"--json=",7);
}
// The actual CLI boolean grammar; -1 is invalid, and callers only assign
// their destination boolean after a successful classification.
inline int token_boolean(const char* input,unsigned long long size) noexcept {
    if (token_equal(input,size,"true",4) || token_equal(input,size,"1",1) ||
        token_equal(input,size,"on",2) || token_equal(input,size,"yes",3)) return 1;
    if (token_equal(input,size,"false",5) || token_equal(input,size,"0",1) ||
        token_equal(input,size,"off",3) || token_equal(input,size,"no",2)) return 0;
    return -1;
}
} // namespace cx::cli
