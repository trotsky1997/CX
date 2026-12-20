import aurora.alpha;

static_assert(aurora::alpha(255, 0) == 128);
int main() { return aurora::alpha(0, 0) != 0; }
