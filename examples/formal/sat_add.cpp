namespace math {
unsigned char sat_add(unsigned char a, unsigned char b) {
    int sum = a + b;
    if (sum > 255) return 255;
    return static_cast<unsigned char>(sum);
}
}
