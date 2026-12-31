// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <forward_list>
#include <utility>

namespace cx::cli {
// Private append-only owner for declaration records. Tail_ always denotes
// this list's live last node, or its own before_begin while empty. No node
// is removed and no iterator is taken from another owner. References stay
// live until destruction; a failed construction cannot advance the tail.
template<class T> class StableAppend {
    std::forward_list<T> items_;
    typename std::forward_list<T>::iterator tail_;
    std::size_t size_=0;
public:
    StableAppend() noexcept : tail_(items_.before_begin()) {}
    StableAppend(const StableAppend&)=delete;
    StableAppend& operator=(const StableAppend&)=delete;
    StableAppend(StableAppend&&)=delete;
    StableAppend& operator=(StableAppend&&)=delete;
    template<class... Args> T& emplace_back(Args&&... args) {
        auto next=items_.emplace_after(tail_,std::forward<Args>(args)...);
        tail_=next;
        ++size_;
        return *tail_;
    }
    std::size_t size() const noexcept { return size_; }
    auto begin() noexcept { return items_.begin(); }
    auto end() noexcept { return items_.end(); }
    auto begin() const noexcept { return items_.begin(); }
    auto end() const noexcept { return items_.end(); }
};
}
