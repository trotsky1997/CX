// The header and module consumers are separate translation units.
import cx.core;
int from_header(cx::Bounded<int, 0, 99>);
int main() {
    auto x = cx::Bounded<int, 0, 99>::make(21);
    return x && from_header(*x) == 42 && cx::core::try_mul(21, 2) == 42 ? 0 : 1;
}
