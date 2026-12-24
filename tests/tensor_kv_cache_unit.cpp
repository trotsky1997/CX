#include "tensor_test.hpp"
#include <cx/tensor/kv_cache.hpp>
using namespace cx::tensor;
int main(){auto cache=KvCache::create(4,2,1,48);REQUIRE(cache);REQUIRE(cache->size()==0);auto empty=cache->keys();REQUIRE(empty);REQUIRE(empty->layout.shape==Shape({0,2}));REQUIRE(empty->storage.empty());auto keys=tensor_test::make({2,2},{1,2,3,4}),values=tensor_test::make({2,1},{10,20});REQUIRE(cache->append(keys.view(),values.view()));REQUIRE(cache->size()==2);auto old=cache->keys(),old_values=cache->values();REQUIRE(old);REQUIRE(old_values);REQUIRE(old->storage.size()==16);REQUIRE(cache->append(*old,*old_values));REQUIRE(cache->size()==4);auto all=cache->keys();REQUIRE(all);REQUIRE(tensor_test::at(*all,{2,1})==2);REQUIRE(tensor_test::at(*all,{3,0})==3);
    auto extra=tensor_test::make({1,2},{9,9}),extra_value=tensor_test::make({1,1},{9});REQUIRE(!cache->append(extra.view(),extra_value.view()));REQUIRE(cache->size()==4);cache->reset();REQUIRE(cache->size()==0);REQUIRE(cache->append(extra.view(),extra_value.view()));auto active=cache->values();REQUIRE(active);REQUIRE(tensor_test::at(*active,{0,0})==9);
    REQUIRE(!KvCache::create(4,2,1,47));auto malformed=extra.view();malformed.storage={};REQUIRE(!cache->append(malformed,extra_value.view()));REQUIRE(cache->size()==1);
}
