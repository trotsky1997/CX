// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cassert>
#include <memory>
#include <optional>

int main() {
    using namespace cx;
    int alive=0;
    struct Resource {
        int& count;
        explicit Resource(int& counter) : count(counter) { ++count; }
        ~Resource() { --count; }
    };
    http::Response response;
    {
        api::App app;
        assert(app.dependencies().scoped<Resource>([&](api::DependencyScope&)
            -> Result<std::shared_ptr<Resource>,api::DependencyError> {
            return std::make_shared<Resource>(alive);
        }));
        api::RouteSpec route;
        route.path="/stream/{name}";
        route.operation_id="stream-name";
        assert(app.add(std::move(route),[](const api::RequestContext& context) {
            assert(context.dependency<Resource>());
            http::Response stream;
            stream.stream=http::ResponseStream::own([&context, sent=false]() mutable -> http::ChunkResult {
                if(sent) return std::optional<std::vector<std::byte>>{};
                sent=true;
                assert(context.dependency<Resource>());
                auto name=context.path_param("name");
                assert(name && *name=="demo");
                assert(context.request().target=="/stream/demo");
                return std::optional<std::vector<std::byte>>{std::vector<std::byte>{std::byte{1}}};
            });
            return stream;
        }));
        http::Request input;
        input.target="/stream/demo";
        response=app.dispatch(input);
        assert(response.stream && alive==1);
    }
    assert(alive==1);
    auto first=response.stream->producer();
    assert(first && *first && (**first).size()==1);
    auto end=response.stream->producer();
    assert(end && !*end);
    response.stream.reset();
    assert(alive==0);
}
