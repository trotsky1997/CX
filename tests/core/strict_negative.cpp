// Borrow an array through a span. CXC Strict must reject an intervening owner write.
#include <span>
int example() {
    int data[2]{};
    std::span<const int, 2> r(data);
    data[0] = 42;
    return r[0];
}
