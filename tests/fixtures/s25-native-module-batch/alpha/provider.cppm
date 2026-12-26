export module sample_alpha;
static int alpha_private(int input) noexcept {
    if (input == 7) return 19;
    return 17;
}
export extern "C" int alpha_choose(int input) noexcept {
    return alpha_private(input);
}
