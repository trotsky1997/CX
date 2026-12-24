int puts(const char*);

/* cx run --mode interpret --argv --argv0 demo --json argv.c -- "two words" "" -flag */
int main(int argc, char** argv) {
    if (argv[argc] != 0) return -1;
    for (int index = 0; index < argc; ++index) puts(argv[index]);
    return argc;
}
