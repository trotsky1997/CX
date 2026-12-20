import aurora.image;

int main() {
    constexpr auto red = aurora::Pixel{255, 0, 0, 255};
    constexpr auto blue = aurora::Pixel{0, 0, 255, 0};
    constexpr auto p = aurora::shrink2(red, blue);
    static_assert(p.r == 255 && p.g == 0 && p.b == 0 && p.a == 128);
    return 0;
}
