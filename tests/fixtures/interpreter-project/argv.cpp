extern "C" int puts(const char*);
int main(int argc, char** argv) {
    if (argc != 5) return -1;
    if (argv[argc] != nullptr) return -2;
    if (argv[1][0] != 'A' || argv[1][1] != ' ' || argv[1][2] != 'B' || argv[1][3] != 0) return -3;
    if (argv[2][0] != 0 || argv[3][0] != '-') return -4;
    for (int index = 0; index < argc; ++index) puts(argv[index]);
    argv[1][0] = 'Z';
    if (argv[1][0] != 'Z') return -5;
    return argc + 37;
}
