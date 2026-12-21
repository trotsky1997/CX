#include <cx/core/bounded.hpp>
int main(int argc, char**) {
    auto i = cx::Bounded<int,0,99>::make(argc);
    if (!i) return 1;
    int n = (*i).value();
#ifdef CX_EXPECT_REJECTION
    int data[99]{};
#else
    int data[100]{};
#endif
    if (n >= 0 && n < 100) return data[n];
    return 0;
}
