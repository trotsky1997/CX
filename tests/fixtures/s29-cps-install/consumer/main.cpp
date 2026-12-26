#include <choice/choose.hpp>

int main() {
    if (CHOICE_ABI != 1) return 1;
    int selected = choose_count(7);
    if (choose_count(8) != 17) return 2;
    if (selected == 42) return 42;
    if (selected == 43) return 43;
    return 3;
}
