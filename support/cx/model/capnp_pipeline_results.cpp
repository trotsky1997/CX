#include "capnp_pipeline_results.hpp"
namespace cx::model::capnp::rpc {
std::expected<cx::Buffer, Error> take_pipeline_result(QuestionResult result) {
    if(result.state==QuestionState::fulfilled && std::holds_alternative<cx::Buffer>(result.value))
        return std::move(result).take_buffer();
    if(result.state==QuestionState::cancelled)
        return std::unexpected(Error{ErrorCode::cancelled,"Pipeline result cancelled"});
    if(result.state==QuestionState::rejected && std::holds_alternative<std::string>(result.value))
        return std::unexpected(Error{ErrorCode::failed,std::move(result).take_error()});
    return std::unexpected(Error{ErrorCode::failed,"Pipeline result is not fulfilled"});
}
}
