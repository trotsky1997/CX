#include <cx/session.hpp>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

int main(int argc, char** argv) {
    cx::dev_session session("viewport", 1);
    const int previous = session.has_previous() ? session.previous().at("x").get<int>() : 0;
    const int x = previous + 16;
    std::printf("viewport x = %d\n", x);
    std::fflush(stdout);
    session.publish({{"x", x}});
    if (argc == 2 && std::string_view(argv[1]) == "--hold") {
        for (;;) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
}
