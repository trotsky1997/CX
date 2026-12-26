#include <cx/core/scalar_buffer_storage.hpp>
int main() {
    cx::ScalarBufferStorage cells{1,2,3,4};
    return cells[4];
}
