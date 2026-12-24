#include <cx/api/metrics.hpp>
#include <cx/api/errors.hpp>
#include <stdexcept>
namespace cx::api {
void Metrics::begin() {
    std::lock_guard lock(mutex_);++snapshot_.started;++snapshot_.active;
}
void Metrics::finish(unsigned status,bool streaming,bool exception,std::chrono::microseconds elapsed) {
    std::lock_guard lock(mutex_);if(snapshot_.active)--snapshot_.active;++snapshot_.completed;
    snapshot_.handler_microseconds+=elapsed.count()>0?static_cast<std::uint64_t>(elapsed.count()):0;
    ++snapshot_.status_class[status>=100&&status<=599?status/100:0];
    if(streaming)++snapshot_.streaming;
    if(exception)++snapshot_.exceptions;
}
MetricsSnapshot Metrics::snapshot() const { std::lock_guard lock(mutex_);return snapshot_; }
cx::http::Middleware metrics(std::shared_ptr<Metrics> collector) {
    if(!collector)throw std::invalid_argument("metrics requires an owned collector");
    return {[collector=std::move(collector)](const cx::http::Request& request,const cx::http::Handler& next) {
        using Clock=std::chrono::steady_clock;
        const auto started=Clock::now();collector->begin();
        auto elapsed=[&]{return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started);};
        try {
            auto response=next(request);
            collector->finish(response.status,response.stream.has_value(),false,elapsed());
            return response;
        } catch(const HttpError& error) {
            auto status=error.problem().status;
            collector->finish(status>=400&&status<=599?status:500,false,true,elapsed());throw;
        } catch(...) { collector->finish(500,false,true,elapsed());throw; }
    }};
}
}
