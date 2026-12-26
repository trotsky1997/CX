extern "C" int core_value(int input) noexcept;

extern "C" int right_value(int input) noexcept {
    if (input == 7) return core_value(8);
    return core_value(7);
}
