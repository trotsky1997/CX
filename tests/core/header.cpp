#include <cx/core.hpp>
int from_header(cx::Bounded<int, 0, 99> x) {
    return *cx::core::try_add(x.value(), x.value());
}
