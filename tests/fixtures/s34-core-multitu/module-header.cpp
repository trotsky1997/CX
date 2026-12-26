#include <cx/core.hpp>
extern "C" int core_header_value() noexcept {
    cx::Utf8Text text;
    if(!text.try_append_scalar(42u))return 1;
    auto result=text.decode_at(0u);
    if(!result.valid()||result.examined!=1u)return 2;
    return static_cast<int>(result.scalar);
}
