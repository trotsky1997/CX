#include <cx/core.hpp>

extern "C" int header_collections() noexcept {
    int sum=0;
    if (cx::checked_add_i32(19,23,sum)!=cx::ScalarNumericStatus::ok || sum!=42) return -1;
    cx::ScalarResult result(sum);
    cx::ScalarStaticVec vector;
    cx::ScalarRing ring;
    if (!vector.try_push(result.value_or(-1)) || !ring.try_push(11) || !ring.try_push(13) ||
        vector.try_pop().value_or(-1)!=42 || ring.try_pop().value_or(-1)!=11 ||
        ring.try_pop().value_or(-1)!=13) return -2;
    cx::ScalarMatrix matrix;
    int out=0;
    if (!matrix.reset(2u,3u,42) || !matrix.set(1u,2u,7) || matrix.transpose()!=6u ||
        !matrix.get(2u,1u,out) || out!=7) return -3;
    return 10;
}
