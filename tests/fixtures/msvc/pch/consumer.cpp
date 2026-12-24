int creator_value();
int main() { return PrefixValue{creator_value()}.value == 3 ? 0 : 1; }
