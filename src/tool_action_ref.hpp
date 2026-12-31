// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <memory>
#include <type_traits>

namespace cx::logging_config {
// Private borrowed synchronous tool action. A live const-callable object
// must outlive invocation; no raw pointer constructor, copy/move, ownership
// or storage beyond the caller's synchronous operation is permitted.
class ToolActionRef {
    const void* context_;
    int (*invoke_)(const void*);
    template<class F> static int call(const void* context) {
        return (*static_cast<const F*>(context))();
    }
public:
    template<class F> explicit ToolActionRef(F& action) noexcept
        :context_(std::addressof(action)),invoke_(&call<F>) {
        static_assert(std::is_same<decltype(static_cast<const F&>(action).operator()()),int>::value,
                      "tool action requires a const object call returning int");
    }
    ToolActionRef(ToolActionRef&)=delete;
    ToolActionRef(const ToolActionRef&)=delete;
    ToolActionRef& operator=(const ToolActionRef&)=delete;
    ToolActionRef(ToolActionRef&&)=delete;
    ToolActionRef& operator=(ToolActionRef&&)=delete;
    int operator()() const { return invoke_(context_); }
};
}
