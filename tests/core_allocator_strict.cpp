// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
// Real strict public PMR allocator value; standard allocator owns its own
// non-null invariant and no raw pointer is explicitly dereferenced here.
int main(){
    std::pmr::monotonic_buffer_resource resource;
    cx::Buffer owner=cx::Buffer::with_size(2,resource);
    if (!owner.uses_resource(resource)) return 1;
    auto clone=owner.clone(owner.get_allocator());
    if (!clone.uses_resource(resource) || clone.size()!=2) return 2;
    auto part=clone.copy_slice(0,1);
    if(!part || !part->uses_resource(resource)) return 3;
    return 0;
}
