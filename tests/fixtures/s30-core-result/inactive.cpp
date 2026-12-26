#include <cx/core/scalar_result_storage.hpp>
int main() {
    cx::ScalarResultStorage result{.value = 42};
    return result.error;
}
