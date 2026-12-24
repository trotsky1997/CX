#pragma once
#include <cx/http/middleware.hpp>
#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
namespace cx::api {
struct MetricsSnapshot {
    std::uint64_t started=0, completed=0, active=0, handler_microseconds=0;
    std::uint64_t streaming=0, exceptions=0;
    std::array<std::uint64_t,6> status_class{};
};
class Metrics {
public:
    void begin();
    void finish(unsigned status,bool streaming,bool exception,std::chrono::microseconds elapsed);
    MetricsSnapshot snapshot() const;
private:
    mutable std::mutex mutex_;
    MetricsSnapshot snapshot_;
};
cx::http::Middleware metrics(std::shared_ptr<Metrics> collector);
}
