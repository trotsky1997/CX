// SPDX-License-Identifier: Apache-2.0
#include "wasm_memory_plan.hpp"
#include <cassert>

int main() {
    using cx::Json;
    auto memory = cx::wasm32_memory_plan(Json::object());
    assert(memory.linker.empty() && memory.initial == 0 && memory.maximum == 0 && memory.stack == 0);
    memory = cx::wasm32_memory_plan({{"initialMemory", 0}, {"maxMemory", 0}, {"stackSize", 0}});
    assert(memory.linker.empty());
    memory = cx::wasm32_memory_plan({{"initialMemory", 65536}, {"maxMemory", 131072}, {"stackSize", 16}});
    assert((memory.linker == cx::Strings{"-Wl,--initial-memory=65536", "-Wl,--max-memory=131072", "-Wl,-z,stack-size=16"}));
    constexpr std::uint64_t limit = 4294967296ull;
    memory = cx::wasm32_memory_plan({{"initialMemory", limit}, {"maxMemory", limit}, {"stackSize", limit - 16}});
    assert(memory.initial == limit && memory.maximum == limit && memory.stack == limit - 16);
    assert(memory.linker[1] == "-Wl,--max-memory=4294967296");
    auto rejects = [&](const Json &config, const char *message) {
        bool rejected = false;
        try { (void)cx::wasm32_memory_plan(config); }
        catch (const cx::internal::Failure &e) {
            assert(e.code == "wasm");
            assert(std::string(e.what()).find(message) != std::string::npos);
            rejected = true;
        }
        assert(rejected);
    };
    rejects({{"initialMemory", limit + 65536}}, "cannot exceed");
    rejects({{"maxMemory", limit + 65536}}, "cannot exceed");
    rejects({{"initialMemory", 42}}, "ordered multiples");
    rejects({{"initialMemory", 131072}, {"maxMemory", 65536}}, "ordered multiples");
    rejects({{"stackSize", 17}}, "16-byte aligned");
    rejects({{"stackSize", limit}}, "16-byte aligned");
    rejects({{"initialMemory", 65536}, {"stackSize", 65536}}, "smaller");
    rejects({{"initialMemory", -1}}, "nonnegative integer");
    rejects({{"maxMemory", 65536.5}}, "nonnegative integer");
    rejects({{"stackSize", "16"}}, "nonnegative integer");
    rejects({{"maxMemory", true}}, "nonnegative integer");
}
