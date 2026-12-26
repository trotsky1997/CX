#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "byte_buffer.hpp"
#include "regex_storage.hpp"

namespace cx {

enum class RegexOp : int { byte, any, split, jump, begin, end, accept };
struct RegexInstruction {
    RegexOp op;
    unsigned int byte;
    int first;
    int second;
};

enum class RegexCompileStatus : int { ok, invalid_syntax, unsupported, budget_exhausted };
struct RegexCompileResult {
    RegexCompileStatus status;
    int error_offset;       // written byte offset, or end; -1 on success
    int bytes_examined;     // actual successful pattern byte reads
    int tokens;            // actual lexed tokens (escape consumes two bytes)
    int states;            // actual candidate states emitted, even on refusal
    int patch_edges;       // actual unresolved edges finalized
    int stack_peak;        // peak of fragment/parenthesis stacks
    int operator_steps;    // actual concatenation, alternation, repetition reductions
};

namespace detail { class RegexCompiler; }

// Immutable through the public surface. A default program has no accepted
// graph; try_state copies a checked physical instruction, never a borrow.
class RegexProgram {
    RegexStateStorage op_{};
    RegexStateStorage byte_{};
    RegexStateStorage first_{};
    RegexStateStorage second_{};
    int count_ = 0;
    int start_ = -1;
    friend class detail::RegexCompiler;

public:
    [[nodiscard]] static constexpr int maximum_states() noexcept { return 64; }
    [[nodiscard]] constexpr int size() const noexcept { return count_; }
    [[nodiscard]] constexpr int start() const noexcept { return start_; }

    [[nodiscard]] constexpr bool try_state(int index, RegexInstruction& out) const noexcept {
        if (index < 0 || index >= count_) return false;
        out.op = static_cast<RegexOp>(op_[index]);
        out.byte = static_cast<unsigned int>(byte_[index]);
        out.first = first_[index];
        out.second = second_[index];
        return true;
    }
};

namespace detail {

// Thompson fragments use their own unresolved edge slots as linked patch
// lists. An edge ID is 2*state + branch (0 first, 1 second). A pending
// list ends at -1. O(1) list joining avoids copying or rescanning branches;
// every finalized edge is visited once. No recursive parse or heap storage.
class RegexCompiler {
    struct Fragment { int start; int head; int tail; };

    RegexProgram program_;
    Fragment fragments_[64]{};
    RegexStateStorage saved_atoms_{};
    RegexStateStorage saved_alts_{};
    int fragment_count_ = 0;
    int depth_ = 0;
    int atoms_ = 0;
    int alts_ = 0;
    int offset_ = 0;
    bool repeatable_ = false;
    bool after_open_ = false;
    RegexCompileResult work_{RegexCompileStatus::ok, -1, 0, 0, 0, 0, 0, 0};

    bool fail(RegexCompileStatus status) noexcept {
        if (work_.status == RegexCompileStatus::ok) {
            work_.status = status;
            work_.error_offset = offset_;
        }
        return false;
    }

    void observe_stack() noexcept {
        if (fragment_count_ > work_.stack_peak) work_.stack_peak = fragment_count_;
        if (depth_ > work_.stack_peak) work_.stack_peak = depth_;
    }

    int emit(RegexOp op, unsigned int byte, int first, int second) noexcept {
        if (program_.count_ == RegexProgram::maximum_states()) {
            fail(RegexCompileStatus::budget_exhausted);
            return -1;
        }
        const int index = program_.count_;
        program_.op_[index] = static_cast<int>(op);
        program_.byte_[index] = static_cast<int>(byte);
        program_.first_[index] = first;
        program_.second_[index] = second;
        ++program_.count_;
        ++work_.states;
        return index;
    }

    int edge_value(int edge) const noexcept {
        return (edge % 2 == 0) ? program_.first_[edge / 2] : program_.second_[edge / 2];
    }

    void set_edge(int edge, int value) noexcept {
        if (edge % 2 == 0) program_.first_[edge / 2] = value;
        else program_.second_[edge / 2] = value;
    }

    bool patch(Fragment fragment, int target) noexcept {
        int edge = fragment.head;
        int remaining = 2 * RegexProgram::maximum_states();
        while (edge >= 0) {
            if (edge >= 2 * program_.count_ || remaining == 0)
                return fail(RegexCompileStatus::budget_exhausted);
            --remaining;
            const int next = edge_value(edge);
            set_edge(edge, target);
            ++work_.patch_edges;
            edge = next;
        }
        return true;
    }

    bool push(Fragment fragment) noexcept {
        if (fragment_count_ == RegexProgram::maximum_states())
            return fail(RegexCompileStatus::budget_exhausted);
        fragments_[fragment_count_] = fragment;
        ++fragment_count_;
        observe_stack();
        return true;
    }

    bool join_concat() noexcept {
        if (fragment_count_ < 2) return fail(RegexCompileStatus::invalid_syntax);
        const Fragment right = fragments_[fragment_count_ - 1];
        const Fragment left = fragments_[fragment_count_ - 2];
        fragment_count_ -= 2;
        if (!patch(left, right.start)) return false;
        ++work_.operator_steps;
        return push(Fragment{left.start, right.head, right.tail});
    }

    bool join_alt() noexcept {
        if (fragment_count_ < 2) return fail(RegexCompileStatus::invalid_syntax);
        const Fragment right = fragments_[fragment_count_ - 1];
        const Fragment left = fragments_[fragment_count_ - 2];
        const int state = emit(RegexOp::split, 0, left.start, right.start);
        if (state < 0) return false;
        fragment_count_ -= 2;
        set_edge(left.tail, right.head);
        ++work_.operator_steps;
        return push(Fragment{state, left.head, right.tail});
    }

    bool add_repeat(unsigned int token) noexcept {
        if (!repeatable_ || atoms_ == 0 || fragment_count_ == 0)
            return fail(after_open_ && token == '?' ? RegexCompileStatus::unsupported
                                                  : RegexCompileStatus::invalid_syntax);
        const Fragment operand = fragments_[fragment_count_ - 1];
        const int state = emit(RegexOp::split, 0, operand.start, -1);
        if (state < 0) return false;
        --fragment_count_;
        const int pending = 2 * state + 1;
        ++work_.operator_steps;
        repeatable_ = false;
        if (token == '?') {
            set_edge(operand.tail, pending);
            return push(Fragment{state, operand.head, pending});
        }
        if (!patch(operand, state)) return false;
        const int start = token == '*' ? state : operand.start;
        return push(Fragment{start, pending, pending});
    }

    bool before_atom() noexcept {
        if (atoms_ > 1) {
            if (!join_concat()) return false;
            --atoms_;
        }
        return true;
    }

    bool add_atom(RegexOp op, unsigned int byte) noexcept {
        if (!before_atom()) return false;
        const int state = emit(op, byte, -1, -1);
        if (state < 0) return false;
        if (!push(Fragment{state, 2 * state, 2 * state})) return false;
        ++atoms_;
        repeatable_ = op != RegexOp::begin && op != RegexOp::end;
        return true;
    }

    // An empty pattern/branch/group has a genuine epsilon instruction.
    bool finish_branch() noexcept {
        if (atoms_ == 0 && !add_atom(RegexOp::jump, 0)) return false;
        while (atoms_ > 1) {
            if (!join_concat()) return false;
            --atoms_;
        }
        return true;
    }

    bool finish_expression() noexcept {
        if (!finish_branch()) return false;
        while (alts_ > 0) {
            if (!join_alt()) return false;
            --alts_;
        }
        return true;
    }

    bool open_group() noexcept {
        if (!before_atom()) return false;
        if (depth_ == RegexProgram::maximum_states())
            return fail(RegexCompileStatus::budget_exhausted);
        saved_atoms_[depth_] = atoms_;
        saved_alts_[depth_] = alts_;
        ++depth_;
        observe_stack();
        atoms_ = 0;
        alts_ = 0;
        repeatable_ = false;
        after_open_ = true;
        return true;
    }

    bool close_group() noexcept {
        if (depth_ == 0) return fail(RegexCompileStatus::invalid_syntax);
        if (!finish_expression()) return false;
        --depth_;
        atoms_ = saved_atoms_[depth_] + 1;
        alts_ = saved_alts_[depth_];
        repeatable_ = true;
        return true;
    }

    static bool escaped_literal(unsigned int byte) noexcept {
        return byte == '\\' || byte == '.' || byte == '*' || byte == '+' ||
               byte == '?' || byte == '(' || byte == ')' || byte == '|' ||
               byte == '^' || byte == '$' || byte == '[' || byte == ']' ||
               byte == '{' || byte == '}';
    }

    bool read(const ByteBuffer& pattern, int offset, unsigned int& byte) noexcept {
        if (!pattern.try_read(offset, byte)) return false;
        ++work_.bytes_examined;
        return true;
    }

    bool token(const ByteBuffer& pattern, unsigned int byte) noexcept {
        if (byte == '(') return open_group();
        if (byte == '*' || byte == '+' || byte == '?') {
            const bool result = add_repeat(byte);
            after_open_ = false;
            return result;
        }
        after_open_ = false;
        if (byte == ')') return close_group();
        if (byte == '|') {
            if (!finish_branch()) return false;
            ++alts_;
            atoms_ = 0;
            repeatable_ = false;
            return true;
        }
        if (byte == '\\') {
            unsigned int escaped = 0;
            if (!read(pattern, offset_ + 1, escaped))
                return fail(RegexCompileStatus::invalid_syntax);
            if (!escaped_literal(escaped)) {
                ++offset_;
                return fail(RegexCompileStatus::unsupported);
            }
            ++offset_;
            return add_atom(RegexOp::byte, escaped);
        }
        if (byte == '[' || byte == ']' || byte == '{' || byte == '}')
            return fail(RegexCompileStatus::unsupported);
        if (byte == '.') return add_atom(RegexOp::any, 0);
        if (byte == '^') return add_atom(RegexOp::begin, 0);
        if (byte == '$') return add_atom(RegexOp::end, 0);
        return add_atom(RegexOp::byte, byte);
    }

public:
    RegexCompileStatus run(const ByteBuffer& pattern, RegexProgram& output) noexcept {
        for (offset_ = 0; offset_ < pattern.size(); ++offset_) {
            unsigned int byte = 0;
            if (!read(pattern, offset_, byte)) {
                fail(RegexCompileStatus::invalid_syntax);
                return work_.status;
            }
            ++work_.tokens;
            if (!token(pattern, byte)) return work_.status;
        }
        if (depth_ != 0) {
            fail(RegexCompileStatus::invalid_syntax);
            return work_.status;
        }
        if (!finish_expression()) return work_.status;
        if (fragment_count_ != 1) {
            fail(RegexCompileStatus::invalid_syntax);
            return work_.status;
        }
        const int accept = emit(RegexOp::accept, 0, -1, -1);
        if (accept < 0) return work_.status;
        const Fragment expression = fragments_[0];
        if (!patch(expression, accept)) return work_.status;
        program_.start_ = expression.start;
        output = program_;   // only complete accepted program is published
        return work_.status;
    }

    void report(RegexCompileResult& output) const noexcept { output = work_; }
};

} // namespace detail

// Bounded regular byte syntax: literal octets, dot (except LF), implicit
// concatenation, |, (), *, +, ?, ^/$ absolute input anchors and escaped
// metacharacters. Backreferences, lookaround, class/count syntax and
// unknown escapes are unsupported; repeated/lazy quantifiers are invalid.
[[nodiscard]] inline RegexCompileStatus compile_regex(const ByteBuffer& pattern,
                                                       RegexProgram& output,
                                                       RegexCompileResult& report) noexcept {
    detail::RegexCompiler compiler;
    const RegexCompileStatus status = compiler.run(pattern, output);
    compiler.report(report);
    return status;
}

} // namespace cx
