// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_deadline.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::model::capnp::rpc {
namespace {

Error cancelled_error(const char* message) {
    return Error{ErrorCode::cancelled, message};
}

} // namespace

std::vector<LocalRpcOutcome> collect_local_rpc(
    LocalRpcSession& session,
    std::span<LocalRpcRequest> requests,
    std::chrono::steady_clock::time_point deadline,
    std::stop_token stop,
    std::size_t max_outstanding) {
    std::vector<LocalRpcOutcome> results;
    results.reserve(requests.size());
    for (std::size_t i = 0; i < requests.size(); ++i) {
        results.emplace_back(std::unexpected(
            Error{ErrorCode::failed, "Request has not completed"}));
    }

    if (max_outstanding == 0) {
        for (auto& result : results) {
            result = std::unexpected(Error{ErrorCode::limit,
                "Maximum outstanding request count must be greater than zero"});
        }
        return results;
    }

    struct OwnedQuestion {
        std::size_t result_index;
        LocalQuestionId question;
    };
    std::vector<OwnedQuestion> outstanding;
    outstanding.reserve(max_outstanding);

    std::size_t next_request = 0;
    while (next_request < requests.size() || !outstanding.empty()) {
        const bool stopped = stop.stop_requested();
        const bool expired = std::chrono::steady_clock::now() >= deadline;
        if (stopped || expired || session.closed()) {
            const char* message = stopped ? "Local RPC collection stopped" :
                expired ? "Local RPC collection deadline expired" :
                         "Local RPC session is closed";
            const ErrorCode code = session.closed() ? ErrorCode::closed : ErrorCode::cancelled;
            while (next_request < requests.size()) {
                results[next_request] = std::unexpected(Error{code, message});
                ++next_request;
            }
            for (const auto& owned : outstanding) {
                auto cancelled = session.cancel(owned.question);
                if (!cancelled && cancelled.error().code != ErrorCode::closed) {
                    results[owned.result_index] = std::unexpected(cancelled.error());
                } else {
                    results[owned.result_index] = std::unexpected(Error{code, message});
                }
            }
            break;
        }

        while (next_request < requests.size() && outstanding.size() < max_outstanding) {
            auto& request = requests[next_request];
            auto submitted = session.submit(request.capability, request.interface_id,
                request.method_id, std::move(request.parameters));
            if (!submitted) {
                results[next_request] = std::unexpected(submitted.error());
            } else {
                outstanding.push_back(OwnedQuestion{next_request, *submitted});
            }
            ++next_request;
        }

        if (outstanding.empty()) continue;

        (void)session.pump(1);
        for (std::size_t i = 0; i < outstanding.size();) {
            auto consumed = session.consume(outstanding[i].question);
            if (!consumed) {
                if (consumed.error().code == ErrorCode::limit) {
                    ++i;
                    continue;
                }
                results[outstanding[i].result_index] = std::unexpected(consumed.error());
                outstanding.erase(outstanding.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }

            auto question_result = std::move(*consumed);
            if (question_result.state == QuestionState::fulfilled) {
                results[outstanding[i].result_index] =
                    std::move(question_result).take_buffer();
            } else if (question_result.state == QuestionState::rejected) {
                results[outstanding[i].result_index] = std::unexpected(
                    Error{ErrorCode::failed, std::move(question_result).take_error()});
            } else {
                results[outstanding[i].result_index] = std::unexpected(
                    cancelled_error("Local RPC question was cancelled"));
            }
            outstanding.erase(outstanding.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    return results;
}

} // namespace cx::model::capnp::rpc
