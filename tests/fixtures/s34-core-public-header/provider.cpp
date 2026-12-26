#include <cx/core.hpp>

// A genuinely separate ordinary Native TU, with actual resource/collection/
// numeric definitions admitted by the selected public header closure.
extern "C" int core_header_provider(int input) {
    cx::ScalarSlotResource slot;
    cx::ResourceOwner<int, cx::ScalarSlotResource> owner(slot);
    if (!owner.replace(input) || owner.empty() || !slot.occupied()) return -1;
    int value = *owner.get();
    owner.reset();
    if (slot.occupied()) return -2;

    using Policy = cx::HeapResource<cx::BoundedBufferBlock<4>>;
    Policy resource;
    cx::BoundedBuffer<4, Policy> buffer(resource);
    if (!buffer.append(value) || !buffer.resize(2u, 35)) return -3;
    int left = 0, right = 0;
    if (!buffer.read(0u, left) || !buffer.read(1u, right)) return -4;

    cx::ScalarStaticVec vec;
    cx::ScalarRing ring;
    if (!vec.try_set_capacity(2) || !vec.try_push(left) ||
        !ring.try_set_capacity(2)) return -5;
    cx::ScalarResult taken = vec.try_pop();
    if (!taken.has_value() || !ring.try_push(taken.value_or(-1))) return -6;
    cx::ScalarResult popped = ring.try_pop();

    cx::ScalarMatrix matrix;
    if (!matrix.reset(1u, 2u, 0) ||
        !matrix.set(0u, 0u, popped.value_or(-1)) ||
        !matrix.set(0u, 1u, right) || matrix.transpose() != 2u) return -7;
    int a = 0, b = 0, sum = 0;
    if (!matrix.get(0u, 0u, a) || !matrix.get(1u, 0u, b) ||
        cx::checked_add_i32(a, b, sum) != cx::ScalarNumericStatus::ok) return -8;
    buffer.reset();
    return sum;
}
