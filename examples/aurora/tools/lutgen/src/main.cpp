#include <fstream>
#include <string>

// CX passes declared input paths, then one fresh output path.
int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    std::ifstream input(argv[1]);
    std::string ramp;
    if (!std::getline(input, ramp) || ramp.size() < 2 || ramp.size() > 256)
        return 3;
    std::ofstream out(argv[2]);
    out << "export module aurora.lut;\n"
           "export namespace aurora {\n"
           "constexpr char shade(unsigned coverage) {\n"
           "    constexpr char lut[] = {";
    for (unsigned char c : ramp) {
        if (c < 32 || c > 126)
            return 4;
        out << unsigned(c) << ',';
    }
    out << "};\n    return lut[(coverage * (sizeof(lut)-1) + 127) / 255];\n}\n}\n";
    out.close();
    return out ? 0 : 5;
}
