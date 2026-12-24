#include <cx/api/metrics.hpp>
#include <cassert>
int main() {
    using namespace cx;
    auto metrics_state=std::make_shared<api::Metrics>();
    auto middleware=api::metrics(metrics_state);
    http::Request request;
    auto response=middleware(request,[](const http::Request&){http::Response result;result.status=201;return result;});
    assert(response.status==201);
    auto state=metrics_state->snapshot();
    assert(state.started==1 && state.completed==1 && !state.active && state.status_class[2]==1);
    bool threw=false;
    try{(void)middleware(request,[](const http::Request&)->http::Response{throw 7;});}catch(int){threw=true;}
    assert(threw && metrics_state->snapshot().exceptions==1 && metrics_state->snapshot().status_class[5]==1);
}
