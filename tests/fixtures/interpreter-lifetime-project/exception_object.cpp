int destroyed = 0;
struct Payload {
    int value;
    ~Payload() noexcept { ++destroyed; }
};
int main() {
    try { throw Payload{42}; }
    catch (const Payload& payload) { if (payload.value != 42 || destroyed != 0) return -1; }
    return destroyed == 1 ? 42 : -2;
}
