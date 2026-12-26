#include <cx/core/bounded_regex.hpp>

static bool literal(cx::ByteBuffer& pattern, const char* bytes) noexcept {
    pattern.clear();
    for (int i = 0; i < 64; ++i) {
        if (bytes[i] == 0) return true;
        if (!pattern.try_append(static_cast<unsigned char>(bytes[i]))) return false;
    }
    return false;
}

static bool state(const cx::RegexProgram& program, int index, cx::RegexOp op,
                  unsigned int byte, int first, int second) noexcept {
    cx::RegexInstruction instruction{};
    return program.try_state(index, instruction) &&
           instruction.op == op && instruction.byte == byte &&
           instruction.first == first && instruction.second == second;
}

static bool graph(const cx::RegexProgram& program) noexcept {
    if (program.size() < 1 || program.size() > 64 ||
        program.start() < 0 || program.start() >= program.size()) return false;
    int accepts = 0;
    for (int i = 0; i < program.size(); ++i) {
        cx::RegexInstruction instruction{};
        if (!program.try_state(i, instruction)) return false;
        if (instruction.op == cx::RegexOp::accept) {
            if (instruction.first != -1 || instruction.second != -1 ||
                instruction.byte != 0) return false;
            ++accepts;
        } else {
            if (instruction.first < 0 || instruction.first >= program.size()) return false;
            if (instruction.op == cx::RegexOp::split) {
                if (instruction.second < 0 || instruction.second >= program.size()) return false;
            } else if (instruction.second != -1) {
                return false;
            }
            if (instruction.op == cx::RegexOp::byte) {
                if (instruction.byte > 255u) return false;
            } else if (instruction.byte != 0) {
                return false;
            }
        }
    }
    return accepts == 1;
}

static bool same(const cx::RegexProgram& first, const cx::RegexProgram& second) noexcept {
    if (first.size() != second.size() || first.start() != second.start()) return false;
    for (int i = 0; i < first.size(); ++i) {
        cx::RegexInstruction instruction{};
        if (!first.try_state(i, instruction) ||
            !state(second, i, instruction.op, instruction.byte,
                   instruction.first, instruction.second)) return false;
    }
    return true;
}

static bool refuse(cx::ByteBuffer& pattern, const char* bytes,
                   cx::RegexProgram& program, const cx::RegexProgram& snapshot,
                   cx::RegexCompileStatus code, int offset) noexcept {
    if (!literal(pattern, bytes)) return false;
    cx::RegexCompileResult result{};
    return cx::compile_regex(pattern, program, result) == code &&
           result.status == code && result.error_offset == offset &&
           result.bytes_examined <= pattern.size() && result.states <= 64 &&
           result.stack_peak <= 64 && same(program, snapshot);
}

int main() {
    cx::RegexProgram program;
    cx::ByteBuffer pattern;
    cx::RegexCompileResult result{};
    cx::RegexInstruction sentinel{cx::RegexOp::accept, 123u, 7, 8};
    if (program.size() != 0 || program.start() != -1 ||
        program.try_state(0, sentinel) || sentinel.byte != 123u ||
        program.maximum_states() != 64) return 1;

    // Real graph witness: concat a with an alternation under star and
    // optional d. Every physical state and resolved edge is checked.
    if (!literal(pattern, "a(b|c)*d?") ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        result.status != cx::RegexCompileStatus::ok ||
        result.error_offset != -1 || result.bytes_examined != 9 ||
        result.tokens != 9 || result.states != 8 || result.patch_edges != 6 ||
        result.operator_steps != 5 || !graph(program) ||
        program.start() != 0 || program.size() != 8) return 2;
    if (!state(program, 0, cx::RegexOp::byte, 'a', 4, -1) ||
        !state(program, 1, cx::RegexOp::byte, 'b', 4, -1) ||
        !state(program, 2, cx::RegexOp::byte, 'c', 4, -1) ||
        !state(program, 3, cx::RegexOp::split, 0, 1, 2) ||
        !state(program, 4, cx::RegexOp::split, 0, 3, 6) ||
        !state(program, 5, cx::RegexOp::byte, 'd', 7, -1) ||
        !state(program, 6, cx::RegexOp::split, 0, 5, 7) ||
        !state(program, 7, cx::RegexOp::accept, 0, -1, -1)) return 3;
    if (program.try_state(-1, sentinel) || program.try_state(8, sentinel) ||
        sentinel.op != cx::RegexOp::accept || sentinel.byte != 123u ||
        sentinel.first != 7 || sentinel.second != 8) return 4;

    // Failure must preserve the actual previous complete compiled graph.
    const cx::RegexProgram snapshot = program;
    int refusals = 0;
    if (!refuse(pattern, "(", program, snapshot, cx::RegexCompileStatus::invalid_syntax, 1)) return 5;
    ++refusals;
    if (!refuse(pattern, ")", program, snapshot, cx::RegexCompileStatus::invalid_syntax, 0)) return 6;
    ++refusals;
    if (!refuse(pattern, "a**", program, snapshot, cx::RegexCompileStatus::invalid_syntax, 2)) return 7;
    ++refusals;
    if (!refuse(pattern, "a*?", program, snapshot, cx::RegexCompileStatus::invalid_syntax, 2)) return 8;
    ++refusals;
    if (!refuse(pattern, "\\", program, snapshot, cx::RegexCompileStatus::invalid_syntax, 0)) return 9;
    ++refusals;
    if (!refuse(pattern, "[a]", program, snapshot, cx::RegexCompileStatus::unsupported, 0)) return 10;
    ++refusals;
    if (!refuse(pattern, "a\\1", program, snapshot, cx::RegexCompileStatus::unsupported, 2)) return 11;
    ++refusals;
    if (!refuse(pattern, "(?=a)", program, snapshot, cx::RegexCompileStatus::unsupported, 1)) return 12;
    ++refusals;
    if (!refuse(pattern, "a{2}", program, snapshot, cx::RegexCompileStatus::unsupported, 1)) return 13;
    ++refusals;
    if (!refuse(pattern, "\\d", program, snapshot, cx::RegexCompileStatus::unsupported, 1)) return 14;
    ++refusals;
    if (refusals != 10) return 15;

    // Empty syntax has an actual epsilon transition, not a missing program.
    pattern.clear();
    if (cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        program.size() != 2 || program.start() != 0 || result.bytes_examined != 0 ||
        result.states != 2 || result.patch_edges != 1 ||
        !state(program, 0, cx::RegexOp::jump, 0, 1, -1) ||
        !state(program, 1, cx::RegexOp::accept, 0, -1, -1)) return 16;
    if (!literal(pattern, "(|a)") ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        !graph(program) || program.size() != 4) return 17;

    // Escaped metacharacter and real literal NUL/high octet.
    pattern.clear();
    if (!pattern.try_append('\\') || !pattern.try_append('+') ||
        !pattern.try_append(0u) || !pattern.try_append(255u) ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        result.bytes_examined != 4 || result.tokens != 3 || program.size() != 4 ||
        !state(program, 0, cx::RegexOp::byte, '+', 1, -1) ||
        !state(program, 1, cx::RegexOp::byte, 0, 2, -1) ||
        !state(program, 2, cx::RegexOp::byte, 255, 3, -1)) return 18;

    if (!literal(pattern, "^x+$") ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        !graph(program) || program.size() != 5 ||
        !state(program, 0, cx::RegexOp::begin, 0, 1, -1) ||
        !state(program, 1, cx::RegexOp::byte, 'x', 2, -1) ||
        !state(program, 2, cx::RegexOp::split, 0, 1, 3) ||
        !state(program, 3, cx::RegexOp::end, 0, 4, -1)) return 19;
    if (!literal(pattern, ".") ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        !state(program, 0, cx::RegexOp::any, 0, 1, -1)) return 20;

    // Exact state budget: 63 literal states plus one accept; 64 literals
    // consume the physical bound and cannot publish an incomplete graph.
    pattern.clear();
    for (int i = 0; i < 63; ++i) if (!pattern.try_append('a')) return 21;
    if (cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        !graph(program) || program.size() != 64 || result.bytes_examined != 63 ||
        result.states != 64 || result.operator_steps != 62 ||
        result.patch_edges != 63) return 22;
    const cx::RegexProgram full_snapshot = program;
    if (!pattern.try_append('a') ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::budget_exhausted ||
        result.error_offset != 64 || result.bytes_examined != 64 ||
        result.states != 64 || !same(program, full_snapshot)) return 23;
    ++refusals;
    if (refusals != 11) return 24;

    // Valid recovery at the same destination after the failed transaction.
    if (!literal(pattern, "a") ||
        cx::compile_regex(pattern, program, result) != cx::RegexCompileStatus::ok ||
        !state(program, 0, cx::RegexOp::byte, 'a', 1, -1) ||
        !state(program, 1, cx::RegexOp::accept, 0, -1, -1) ||
        result.bytes_examined != 1 || result.states != 2 || !graph(program)) return 25;
    return 42;
}
