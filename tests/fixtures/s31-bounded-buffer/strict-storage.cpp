#include <cx/core/scalar_buffer_storage.hpp>
int main() {
    cx::ScalarBufferStorage cells{1,2,3,4};
    cells[2]=42;
    return cells[2];
}
