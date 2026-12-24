extern "C" int putchar(int);
struct Guard {
    ~Guard() noexcept { putchar('D'); }
};
int main() {
    Guard alive;
    throw 17;
}
