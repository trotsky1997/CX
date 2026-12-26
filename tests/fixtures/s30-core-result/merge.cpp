#include <cx/core/scalar_result_storage.hpp>
int choose(bool valid) noexcept {
    cx::ScalarResultStorage result{.value = 42};
    if (valid) result.error = 17;
    return result.value;
}
int main() { return choose(false); }
