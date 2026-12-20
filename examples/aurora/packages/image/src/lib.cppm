export module aurora.image;
export import aurora.model;

export namespace aurora {
/// Average two straight-alpha pixels. Colors are weighted by coverage and ties round up.
/// Fully transparent results have zero RGB, regardless of the hidden input colors.
constexpr Pixel shrink2(Pixel x, Pixel y) {
    unsigned alpha = x.a + y.a;
    if (!alpha)
        return {};
    auto channel = [&](unsigned a, unsigned b) { return (a * x.a + b * y.a + alpha / 2) / alpha; };
    return {channel(x.r, y.r), channel(x.g, y.g), channel(x.b, y.b), (alpha + 1) / 2};
}

/// Downsample an evenly divisible square image with a box filter.
/// The caller supplies a row buffer, a pixel reader and a sink that consumes each row.
template <class Row, class Read, class Emit>
bool thumbnail(unsigned side, unsigned width, Row &row, Read read, Emit emit) {
    if (!width || !side || side % width != 0 || side > 65536)
        return false;
    row.resize(width);
    const auto stride = side / width;
    const auto count = static_cast<unsigned long long>(stride) * stride;
    for (unsigned y = 0; y < width; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            unsigned long long a = 0, r = 0, g = 0, b = 0;
            for (unsigned dy = 0; dy < stride; ++dy) {
                for (unsigned dx = 0; dx < stride; ++dx) {
                    const auto p = read(x * stride + dx, y * stride + dy);
                    a += p.a;
                    r += p.r * p.a;
                    g += p.g * p.a;
                    b += p.b * p.a;
                }
            }
            auto channel = [a](unsigned long long sum) {
                return a ? static_cast<unsigned>((sum + a / 2) / a) : 0u;
            };
            row.at(x) = Pixel{channel(r), channel(g), channel(b),
                              static_cast<unsigned>((a + count / 2) / count)};
        }
        emit(y, row);
    }
    return true;
}
} // namespace aurora
