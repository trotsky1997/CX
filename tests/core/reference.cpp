#include "core_reference.hpp"
#include <cx/core/model.hpp>
#include <cassert>
#include <fstream>
namespace cx {
string read(const Path& p) {
    std::ifstream file(p);
    return string(std::istreambuf_iterator<char>(file), {});
}
}
int main(int argc, char** argv) {
    assert(argc == 2);
    auto hits = cx::core_reference(argv[1], "cx::write").at("matches");
    assert(hits.size() == 4);
    auto signature = hits.front().at("signature").get<std::string>();
    assert(cx::core_reference(argv[1], signature).at("matches").size() == 1);
    try { (void)cx::core_reference(argv[1], "cx::missing"); }
    catch (const cx::Error& e) { return e.code == "reference" ? 0 : 1; }
    return 1;
}
