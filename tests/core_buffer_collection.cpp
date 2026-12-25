// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <cassert>
#include <limits>
#include <type_traits>
#include <utility>
using namespace cx;
template<class T> concept element_borrow = requires(T&& t) {std::forward<T>(t).try_at(0);};
template<class T> concept range_borrow = requires(T&& t) {std::forward<T>(t).slice(0,1);};
template<class T> concept explicit_narrow = requires(T& t) {t.template try_at<unsigned char>(256);};
static_assert(element_borrow<Buffer&> && element_borrow<const Buffer&> && !element_borrow<Buffer> && !element_borrow<const Buffer>);
static_assert(range_borrow<Buffer&> && range_borrow<const Buffer&> && !range_borrow<Buffer> && !range_borrow<const Buffer>);
static_assert(!explicit_narrow<Buffer>);
static_assert(std::same_as<decltype(std::declval<const Buffer&>().try_at(0)),Result<std::reference_wrapper<const std::byte>>>);
static_assert(std::same_as<decltype(std::declval<const Buffer&>().slice(0,1)),Result<Bytes>>);
int main() {
    auto data=Buffer::with_size(4);
    using Position=Bounded<int,0,8>;
    const auto two=Position::make(2).value();
    auto item=data.try_at(two);assert(item);item->get()=std::byte{42};
    assert(data.try_at(2)->get()==std::byte{42});
    assert(!data.try_at(-1) && !data.try_at(std::numeric_limits<std::uint64_t>::max()));
    auto part=data.slice(1,two);assert(part && part->size()==2 && (*part)[1]==std::byte{42});
    assert(!data.slice(2,-1) && !data.slice(std::numeric_limits<std::uint64_t>::max(),0));
    auto tail=data.slice(data.size(),0);assert(tail && tail->empty());
    assert(!data.copy_slice(-1,1) && !data.copy_slice(0,std::numeric_limits<std::uint64_t>::max()));
    auto owner=data.copy_slice(1,two);assert(owner && owner->size()==2);
    data.clear();assert(owner->try_at(1)->get()==std::byte{42});
    assert(!data.try_at(two) && !data.slice(0,1)); // revalidate live extent
}
