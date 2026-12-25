#include "tensor_test.hpp"
#include <cx/tensor/kv_cache.hpp>
using namespace cx::tensor;
int main(){auto cache=KvCache::create(4,2,1,48);REQUIRE(cache);REQUIRE(cache->size()==0);auto empty=cache->keys();REQUIRE(empty);REQUIRE(empty->layout.shape==Shape({0,2}));REQUIRE(empty->storage.empty());auto keys=tensor_test::make({2,2},{1,2,3,4}),values=tensor_test::make({2,1},{10,20});REQUIRE(cache->append(keys.view(),values.view()));REQUIRE(cache->size()==2);auto old=cache->keys(),old_values=cache->values();REQUIRE(old);REQUIRE(old_values);REQUIRE(old->storage.size()==16);REQUIRE(cache->append(*old,*old_values));REQUIRE(cache->size()==4);auto all=cache->keys();REQUIRE(all);REQUIRE(tensor_test::at(*all,{2,1})==2);REQUIRE(tensor_test::at(*all,{3,0})==3);
    auto extra=tensor_test::make({1,2},{9,9}),extra_value=tensor_test::make({1,1},{9});REQUIRE(!cache->append(extra.view(),extra_value.view()));REQUIRE(cache->size()==4);cache->reset();REQUIRE(cache->size()==0);REQUIRE(cache->append(extra.view(),extra_value.view()));auto active=cache->values();REQUIRE(active);REQUIRE(tensor_test::at(*active,{0,0})==9);
    REQUIRE(!KvCache::create(4,2,1,47));auto malformed=extra.view();malformed.storage={};REQUIRE(!cache->append(malformed,extra_value.view()));REQUIRE(cache->size()==1);

    // Unit: moved-from state has no capacity, active length or data access.
    auto moved=std::move(*cache);
    REQUIRE(cache->size()==0&&cache->capacity()==0&&cache->key_features()==0&&cache->value_features()==0);
    auto bad_keys=cache->keys(),bad_values=cache->values();
    auto bad_append=cache->append(extra.view(),extra_value.view());
    REQUIRE(!bad_keys&&bad_keys.error().code==ErrorCode::invalid_data);
    REQUIRE(!bad_values&&bad_values.error().code==ErrorCode::invalid_data);
    REQUIRE(!bad_append&&bad_append.error().code==ErrorCode::invalid_data);
    REQUIRE(moved.size()==1&&moved.capacity()==4&&moved.key_features()==2);
    auto moved_values=moved.values(); REQUIRE(moved_values);
    REQUIRE(moved_values->storage.data()==active->storage.data());
    REQUIRE(tensor_test::at(*active,{0,0})==9);
    // Actual cache transition probe: move-assign active fixed allocation, append
    // from live borrowed source, then continue consuming both old and new views.
    auto destination=KvCache::create(1,1,1,8);REQUIRE(destination);
    *destination=std::move(moved);
    REQUIRE(moved.size()==0&&moved.capacity()==0&&!moved.keys());
    REQUIRE(destination->size()==1&&destination->capacity()==4);
    auto borrowed_keys=destination->keys(), borrowed_values=destination->values();
    REQUIRE(borrowed_keys&&borrowed_values);
    REQUIRE(borrowed_values->storage.data()==active->storage.data());
    REQUIRE(destination->append(*borrowed_keys,*borrowed_values));
    auto continued=destination->values();REQUIRE(continued);
    REQUIRE(continued->storage.data()==active->storage.data()&&destination->size()==2);
    REQUIRE(tensor_test::at(*continued,{1,0})==9&&tensor_test::at(*active,{0,0})==9);
    auto& same=*destination;*destination=std::move(same);REQUIRE(destination->size()==2);
    auto zero=KvCache::create(0,2,1,0);REQUIRE(zero&&zero->keys()&&zero->values());
    moved=std::move(*zero);REQUIRE(moved.capacity()==0&&moved.keys()&&moved.values());
    std::puts("instrumentation: KV allocation transferred twice, live view retained through append and self-assignment");
}
