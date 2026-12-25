void conditional() noexcept(NATIVE_NOEXCEPT_FLAG) {}
void fixed_true() noexcept {}
void fixed_false() noexcept(false) {}
void ordinary() {}
int independent = 0;
