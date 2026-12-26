#include <cx/core/scalar_result_storage.hpp>
int choose(bool valid) noexcept {
    cx::ScalarResultStorage result{.error = 17};
    if (valid) {
        result.value = 42;
        return result.value;
    } else {
        return result.error;
    }
}
int main() {
    if (choose(false) != 17) return 1;
    return choose(true);
}
