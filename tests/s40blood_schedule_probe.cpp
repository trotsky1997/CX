// SPDX-License-Identifier: Apache-2.0
// Read one batch of concrete actions. The Python checker owns the model,
// ordering checks, on-disk checks, counterexample reduction and replay.
#include "native_dag_transaction.hpp"
#include "package_schedule.hpp"
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>

namespace {
using namespace cx;
void put(const Path &file, const string &data) {
    std::ofstream out(file, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out)
        throw std::runtime_error("could not stage a product");
}

struct Abort {};
Json transaction(const Path &parent, const string &generation, const string &operations) {
    Json steps = Json::array();
    try {
        NativeDagTransaction tx(parent, generation);
        for (char op : operations) {
            string outcome = "ok";
            try {
                switch (op) {
                case 'a': (void)tx.product("a"); break;
                case 'b': (void)tx.product("b"); break;
                case 'A': put(tx.product("a"), "A"); break;
                case 'B': put(tx.product("b"), "B"); break;
                case 'e': put(tx.product("a"), ""); break;
                case 'x': put(tx.directory() / "foreign", "unclaimed"); break;
                case 'c': tx.commit(); break;
                case '!': throw Abort{};
                default: throw std::runtime_error("unknown transaction operation");
                }
            } catch (const internal::Failure &failure) {
                outcome = failure.code;
            }
            steps.push_back({{"outcome", outcome}, {"visible", fs::exists(parent / generation)}});
        }
    } catch (const Abort &) {
        steps.push_back({{"outcome", "abort"}, {"visible", fs::exists(parent / generation)}});
    }
    return {{"steps", steps}};
}

struct Callbacks {
    std::mutex mutex;
    std::vector<int> events;
    unsigned active = 0;
    struct Lease {
        Callbacks &calls;
        int id;
        Lease(Callbacks &calls, int id) : calls(calls), id(id) {
            std::lock_guard held(calls.mutex);
            ++calls.active;
            calls.events.push_back(id);
        }
        ~Lease() {
            std::lock_guard held(calls.mutex);
            calls.events.push_back(-id);
            --calls.active;
        }
    };
};

Json schedule(const Path &parent, const string &generation, const Json &input) {
    auto plan = make_package_schedule(input.at("graph"), "link/root", "product/root");
    const auto &yields = input.at("yields");
    int failure = input.at("failure").get<int>();
    int jobs = input.at("jobs").get<int>();
    DispatchReport report;
    Callbacks calls;
    calls.events.reserve(2 * plan.ids.size());
    bool caught = false;
    {
        NativeDagTransaction tx(parent, generation);
        try {
            plan.run(jobs, [&](size_t i) {
                Callbacks::Lease lease(calls, static_cast<int>(i) + 1);
                for (auto p : plan.needs.at(i)) {
                    if (!fs::is_regular_file(tx.directory() / std::to_string(p)))
                        throw std::runtime_error("consumer ran without its staged prerequisite");
                }
                auto count = yields.at(i).get<unsigned>();
                for (unsigned n = 0; n < count; ++n)
                    std::this_thread::yield();
                put(tx.product(std::to_string(i)), plan.ids.at(i));
                if (static_cast<int>(i) == failure)
                    throw std::runtime_error("injected action failure");
            }, report);
        } catch (const std::runtime_error &error) {
            if (string(error.what()) != "injected action failure")
                throw;
            caught = true;
        }
        if (fs::exists(parent / generation))
            throw std::runtime_error("published before commit");
        if (!caught)
            tx.commit();
    }
    std::lock_guard held(calls.mutex);
    Json events = Json::array();
    for (int step : calls.events)
        events.push_back(step);
    return {{"caught", caught}, {"active", calls.active}, {"callbacks", events},
            {"report", plan.data(report)}};
}
} // namespace

int main(int argc, char **argv) {
    using namespace cx;
    if (argc != 3)
        return 1;
    try {
        auto size = fs::file_size(argv[1]);
        if (!size || size > 4 * 1024 * 1024)
            return 2;
        string text(static_cast<size_t>(size), '\0');
        std::ifstream stream(argv[1], std::ios::binary);
        if (!stream.read(text.data(), static_cast<std::streamsize>(size)))
            return 3;
        auto cases = Json::parse(text);
        Path root(argv[2]);
        if (!cases.is_array() || !fs::create_directory(root))
            return 4;
        for (size_t i = 0; i < cases.size(); ++i) {
            const auto &test = cases.at(i);
            auto id = std::to_string(i);
            auto row = test.contains("ops")
                ? transaction(root, id, test.at("ops").get<string>())
                : schedule(root, id, test);
            std::cout << row.dump() << std::endl;
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\n";
        return 5;
    }
    return 0;
}
