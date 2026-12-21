// SPDX-License-Identifier: Apache-2.0
#ifdef CX_CORE_NAMED_INTERFACE
// CX tracks named modules in the build graph. Keep the definitions in the
// global module so header and module consumers share the same C++ types.
module;
// Older MinGW headers use static inline for this wrapper in C++ too.
// A named module cannot expose it through libstdc++'s inline gthread calls.
#if defined(__MINGW32__) && !defined(WINPTHREAD_COND_DECL)
#define WINPTHREAD_COND_DECL inline
#define CX_CORE_UNDEF_COND_DECL
#endif
#include "core.hpp"
#ifdef CX_CORE_UNDEF_COND_DECL
#undef WINPTHREAD_COND_DECL
#undef CX_CORE_UNDEF_COND_DECL
#endif
export module cx.core;
export namespace cx {
    using ::cx::Bounded;
    namespace core {
        using ::cx::core::Integer;
        using ::cx::core::less;
        using ::cx::core::fits;
        using ::cx::core::valid_slice;
        using ::cx::core::Errc;
        using ::cx::core::Error;
        using ::cx::core::Result;
        using ::cx::core::Bounded;
        using ::cx::core::try_add;
        using ::cx::core::try_sub;
        using ::cx::core::try_mul;
        using ::cx::core::slice;
        using ::cx::core::at;
        using ::cx::core::Arena;
        using ::cx::core::StaticVector;
    }
}
#else
export module cx.core;
export import "core.hpp";
#endif
