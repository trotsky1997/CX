// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_questions.hpp>
#include <cassert>
#include <cstdint>
#include <limits>

using namespace cx::model::capnp::rpc::standard;

namespace {
using Error = Questions::Error;

void outgoing_lifecycle() {
    Questions q(2, 2);
    auto a = q.reserve(42);
    auto b = q.reserve(7);
    assert(a && b);
    assert(q.reserve(42).error == Error::duplicate);
    assert(q.reserve().error == Error::capacity);

    Return rb; rb.answer = 7;
    assert(q.receive(rb) == Error::none);
    assert(q.receive(rb) == Error::duplicate);
    assert(q.state(*b.handle)->returned);
    assert(!q.state(*b.handle)->finished);
    assert(q.reserve(7).error == Error::duplicate);
    Finish fb; fb.question = 7;
    assert(q.sent(*b.handle, fb) == Error::none);
    assert(!q.state(*b.handle));
    assert(q.receive(rb) == Error::stale);

    Finish fa; fa.question = 42;
    assert(q.sent(*a.handle, fa) == Error::none);
    assert(q.sent(*a.handle, fa) == Error::duplicate);
    assert(q.reserve(42).error == Error::duplicate);
    Return ra; ra.answer = 42;
    assert(q.receive(ra) == Error::none);
    auto reused = q.reserve(42);
    assert(reused);
    assert(q.sent(*a.handle, fa) == Error::stale);
    assert(q.cancel(*a.handle) == Error::stale);
    assert(q.state(*reused.handle));
}

void inbound_and_directions() {
    Questions q(1, 2);
    auto out = q.reserve(9);
    Bootstrap boot; boot.question = 9;
    auto in = q.begin(boot);
    assert(out && in);
    assert(q.begin(boot).error == Error::duplicate);
    Call call; call.question = 10;
    auto other = q.begin(call);
    assert(other);
    call.question = 11;
    assert(q.begin(call).error == Error::capacity);
    Finish finish; finish.question = 9;
    assert(q.receive(finish) == Error::none);
    assert(q.receive(finish) == Error::duplicate);
    assert(q.state(*in.handle)->cancelled);
    assert(q.state(*out.handle) && !q.state(*out.handle)->finished);
    Return answer; answer.answer = 9; answer.kind = ReturnKind::canceled;
    assert(q.sent(*in.handle, answer) == Error::none);
    assert(q.receive(finish) == Error::stale);
    assert(q.state(*out.handle));
    assert(q.sent(*out.handle, answer) == Error::invalid);
    assert(q.receive(answer) == Error::none);
    assert(q.state(*out.handle)->cancelled);
    assert(q.sent(*out.handle, finish) == Error::none);

    Return other_answer; other_answer.answer = 10;
    assert(q.sent(*other.handle, other_answer) == Error::none);
    assert(q.sent(*other.handle, other_answer) == Error::duplicate);
    finish.question = 10;
    assert(q.receive(finish) == Error::none);
    assert(q.incoming_count() == 0 && q.outgoing_count() == 0);
}

void no_finish_and_cancellation() {
    Questions q(2, 2);
    auto out = q.reserve(std::numeric_limits<std::uint32_t>::max());
    assert(out);
    assert(q.cancel(*out.handle) == Error::none);
    assert(q.cancel(*out.handle) == Error::duplicate);
    assert(q.outgoing_count() == 1);
    Return r; r.answer = out.handle->id; r.no_finish_needed = true;
    assert(q.receive(r) == Error::none);
    assert(q.outgoing_count() == 0);
    assert(q.receive(r) == Error::stale);

    Call call; call.question = 0;
    auto in = q.begin(call);
    assert(in);
    r.answer = 0;
    assert(q.sent(*in.handle, r) == Error::none);
    assert(q.incoming_count() == 0);
    Finish f; f.question = 0;
    assert(q.receive(f) == Error::stale);

    auto next = q.reserve();
    assert(next && next.handle->id == 0);
    assert(q.sent(*next.handle, f) == Error::none);
    assert(q.outgoing_count() == 1);
    r.answer = 0;
    assert(q.receive(r) == Error::none);
    assert(q.outgoing_count() == 0);
}

void close_and_invalid_messages() {
    Questions q(1, 1);
    auto out = q.reserve(3);
    Call c; c.question = 4;
    auto in = q.begin(c);
    assert(out && in);
    Finish f; f.question = 2;
    assert(q.sent(*out.handle, f) == Error::invalid);
    assert(q.receive(f) == Error::stale);
    Return r; r.answer = 2;
    assert(q.receive(r) == Error::stale);
    q.close();
    q.close();
    assert(q.closed());
    assert(!q.state(*out.handle) && !q.state(*in.handle));
    assert(q.outgoing_count() == 0 && q.incoming_count() == 0);
    assert(q.reserve().error == Error::closed);
    assert(q.begin(c).error == Error::closed);
    assert(q.receive(r) == Error::closed);
    assert(q.receive(f) == Error::closed);
    assert(q.sent(*out.handle, f) == Error::closed);
    assert(q.cancel(*in.handle) == Error::closed);

    Questions disabled(0, 0);
    assert(disabled.reserve().error == Error::capacity);
    assert(disabled.begin(c).error == Error::capacity);
}
}

int main() {
    outgoing_lifecycle();
    inbound_and_directions();
    no_finish_and_cancellation();
    close_and_invalid_messages();
}
