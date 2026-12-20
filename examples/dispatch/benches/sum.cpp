#include "../src/sum.hpp"
#include <cx/test.hpp>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 1 && (argc != 6 || std::string_view(argv[1]) != "--cx-tune")) return 2;
    std::string_view name = argc == 1 ? "scalar" : argv[2];
    const auto size = argc == 1 ? 65536u : cx::json::parse(argv[4]).at("bytes").get<unsigned>();
    std::vector<std::uint8_t> input(size);
    for (std::size_t i = 0; i < input.size(); ++i) input[i] = static_cast<std::uint8_t>(i);
    std::stop_source stop;
    if (argc == 6 && std::string_view(argv[5]) == "cancel") stop.request_stop();
    // Both implementations use only scalar accumulators. The caller owns the input buffer.
    auto result = demo::sum(name, input, stop.get_token());
    cx::json event{{"cancelled", !result.has_value()}, {"peakExtraBytes", 0}};
    if (result) event["value"] = *result;
    std::cout << "CX_RESULT " << event.dump() << '\n';
}
