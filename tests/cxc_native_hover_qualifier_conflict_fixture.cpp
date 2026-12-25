NATIVE_DECL int variable = 7;
NATIVE_DECL int conditional() noexcept(NATIVE_NOEXCEPT_FLAG) { return 7; }
constexpr int stable_const = 9;
void stable_noexcept() noexcept {}
