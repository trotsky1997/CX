import relay.api;
const int& probe() {
    int local = 42;
    return identity(local);
}
