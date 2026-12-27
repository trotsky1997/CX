// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <iterator>
#include <utility>

// Distinct fixture implementing the actual dependent expression pattern:
// specialization selected only with both real begin/end expressions,
// followed by a nested return type whose runtime value holds the
// original iterator identities. No private reconstruction of vendor.
namespace selected_probe {
using std::begin;
using std::end;
template<class... T> struct MakeVoid { using type=void; };
template<class... T> using Void=typename MakeVoid<T...>::type;
template<class I> struct Adapter {
    I first;
    I last;
    bool empty() const { return first==last; }
};
template<class I> Adapter<I> pair_adapter(I first,I last) { return {first,last}; }
template<class C,class Enable=void> struct Factory {};
template<class C> struct Factory<C,Void<decltype(begin(std::declval<C>()),end(std::declval<C>()))>> {
    using adapter_type=decltype(pair_adapter(begin(std::declval<C>()),end(std::declval<C>())));
    static adapter_type create(const C& owner) { return pair_adapter(begin(owner),end(owner)); }
};
template<class C> typename Factory<C>::adapter_type container_adapter(const C& owner) {
    return Factory<C>::create(owner);
}
}
