export module aurora.model;

export namespace aurora {
/// Linear, straight-alpha RGBA. Each channel is an integer in the range 0 to 255.
struct Pixel {
    unsigned r, g, b, a;
};
} // namespace aurora
