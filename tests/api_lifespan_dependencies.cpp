// SPDX-License-Identifier: Apache-2.0
#include <cx/api/lifespan_dependencies.hpp>

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Database { explicit Database(std::vector<std::string>& events) : events(events) { events.push_back("database+"); } std::vector<std::string>& events; ~Database() { events.push_back("database-"); } };
struct Cache { explicit Cache(std::vector<std::string>& events) : events(events) { events.push_back("cache+"); } std::vector<std::string>& events; ~Cache() { events.push_back("cache-"); } };
struct Service { explicit Service(std::vector<std::string>& events) : events(events) { events.push_back("service+"); } std::vector<std::string>& events; ~Service() { events.push_back("service-"); } };
}

int main() {
    using cx::api::LifespanDependencies;
    {
        std::vector<std::string> events;
        LifespanDependencies graph;
        assert(graph.provide<Service, Cache>([&](std::shared_ptr<Cache>) { return std::make_shared<Service>(events); }));
        assert(graph.provide<Cache, Database>([&](std::shared_ptr<Database>) { return std::make_shared<Cache>(events); }));
        assert(graph.provide<Database>([&] { return std::make_shared<Database>(events); }));
        auto started = graph.start();
        assert(started);
        assert((events == std::vector<std::string>{"database+", "cache+", "service+"}));
        auto shutdown = started->close();
        assert(!shutdown);
        assert((events == std::vector<std::string>{"database+", "cache+", "service+", "service-", "cache-", "database-"}));
    }
    {
        std::vector<std::string> events;
        LifespanDependencies graph;
        assert(graph.provide<Database>([&] { return std::make_shared<Database>(events); }));
        assert(graph.provide<Cache, Database>([&](std::shared_ptr<Database>) -> std::shared_ptr<Cache> {
            throw std::runtime_error("cache startup failed");
        }));
        auto started = graph.start();
        assert(!started);
        assert(started.error().stage == cx::api::LifespanStage::startup);
        assert((events == std::vector<std::string>{"database+", "database-"}));
    }
}
