extern "C" int left_value(int input) noexcept;
extern "C" int right_value(int input) noexcept;

int main() {
    if (left_value(7) != 19) return 1;
    if (left_value(8) != 17) return 2;
    if (right_value(7) != 17) return 3;
    if (right_value(8) != 19) return 4;
    return 42;
}
