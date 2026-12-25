int consume(long arg);
long example(int input) {
    long initialized = input;
    consume(input);
    return input;
}
