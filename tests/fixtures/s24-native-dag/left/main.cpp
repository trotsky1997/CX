extern "C" int core_value(int input) noexcept;

extern "C" int left_value(int input) noexcept {
    return core_value(input);
}
