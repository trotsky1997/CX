export module sample_beta;
static int beta_private(int input) noexcept {
    if (input == 7) return 17;
    return 19;
}
export extern "C" int beta_choose(int input) noexcept {
    return beta_private(input);
}
