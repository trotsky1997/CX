#include <cx/core/scalar_result_storage.hpp>
int main() {
    cx::ScalarResultStorage result{.value = 42};
    result.error = 17;
    return result.value;
}
