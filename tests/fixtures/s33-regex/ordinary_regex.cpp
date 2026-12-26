#include <cx/core/bounded_regex.hpp>
#include <cx/core/regex_match.hpp>
#include <cx/core/scalar_regex.hpp>

static bool load(cx::ByteBuffer& bytes, const char* source, int size) {
    bytes.clear();
    for (int i=0;i<size;++i)
        if (!bytes.try_append(static_cast<unsigned>(static_cast<unsigned char>(source[i])))) return false;
    return true;
}

static bool match_counts(const cx::RegexMatchResult& r, int states, int len) {
    // Per-position dedup is a bound on actual unique state visits, not
    // on the number of ambiguous paths through the NFA.
    const unsigned span=static_cast<unsigned>(states*(len+1));
    return r.program_checks==static_cast<unsigned>(states) &&
        r.state_visits<=span && r.epsilon_visits<=r.state_visits &&
        r.transition_checks<=span && r.transition_matches<=r.transition_checks &&
        r.input_bytes<=static_cast<unsigned>(len) && r.work_steps<=6u*span+states+len;
}

static bool ambiguous() {
    cx::ByteBuffer pattern,input;
    if (!load(pattern,"(a|aa)*b",8)) return false;
    cx::RegexProgram program;
    cx::RegexCompileResult compile{};
    if (cx::compile_regex(pattern,program,compile)!=cx::RegexCompileStatus::ok || compile.status!=cx::RegexCompileStatus::ok || compile.bytes_examined!=8 ||
        compile.states!=program.size() || program.size()!=7) return false;
    const int states=program.size();
    // Exercise every admitted positive length, with/without terminal b.
    // The 63 a prefix has exponentially many partitions for a naive
    // backtracking engine; actual production work must stay bounded.
    for (int len=1;len<=64;++len) {
        input.clear();
        for (int i=1;i<len;++i) if (!input.try_append(97)) return false;
        if (!input.try_append(98)) return false;
        cx::RegexMatchResult yes{};
        if (cx::match_regex(program,input,cx::RegexMatchMode::full,yes)!=cx::RegexMatchStatus::matched ||
            !yes.matched() || yes.begin!=0 || yes.end!=len ||
            yes.input_bytes!=static_cast<unsigned>(len) || !match_counts(yes,states,len)) return false;
        if (!input.try_set(len-1,97)) return false;
        cx::RegexMatchResult no{};
        if (cx::match_regex(program,input,cx::RegexMatchMode::full,no)!=cx::RegexMatchStatus::no_match ||
            no.matched() || no.begin!=-1 || no.end!=-1 ||
            no.input_bytes!=static_cast<unsigned>(len) || !match_counts(no,states,len)) return false;
        if (len==64) {
            if (yes.state_visits!=384 || yes.epsilon_visits!=128 || yes.transition_checks!=255 ||
                yes.transition_matches!=189 || yes.work_steps!=1156 ||
                no.state_visits!=389 || no.epsilon_visits!=130 || no.transition_checks!=255 ||
                no.transition_matches!=191 || no.work_steps!=1167) return false;
            // The prior successful execution reports the actual exact budget.
            // Reuse that measured value as a boundary, not a guessed baseline.
            if (!input.try_set(len-1,98) || yes.work_steps<2) return false;
            cx::RegexMatchResult exact{};
            if (cx::match_regex(program,input,cx::RegexMatchMode::full,exact,yes.work_steps)!=cx::RegexMatchStatus::matched ||
                exact.begin!=0 || exact.end!=64 || exact.work_steps!=yes.work_steps) return false;
            if (cx::match_regex(program,input,cx::RegexMatchMode::full,exact,yes.work_steps-1)!=cx::RegexMatchStatus::budget_exceeded ||
                exact.matched() || exact.begin!=-1 || exact.end!=-1 || exact.work_steps>yes.work_steps-1) return false;
        }
    }
    // Invalid/unsupported source and a legal pattern needing 65 NFA
    // states must not replace the accepted graph.
    cx::RegexInstruction saved[64];
    for (int i=0;i<states;++i) if (!program.try_state(i,saved[i])) return false;
    const int start=program.start();
    const cx::RegexCompileStatus invalid=cx::RegexCompileStatus::invalid_syntax;
    const cx::RegexCompileStatus unsupported=cx::RegexCompileStatus::unsupported;
    if (!load(pattern,"a(",2) || cx::compile_regex(pattern,program,compile)!=invalid || compile.error_offset!=2 ||
        !load(pattern,"[a]",3) || cx::compile_regex(pattern,program,compile)!=unsupported || compile.error_offset!=0 ||
        !load(pattern,"a\\1",3) || cx::compile_regex(pattern,program,compile)!=unsupported || compile.error_offset!=2) return false;
    pattern.clear();
    for (int i=0;i<64;++i) if (!pattern.try_append(97)) return false;
    if (cx::compile_regex(pattern,program,compile)!=cx::RegexCompileStatus::budget_exhausted || compile.error_offset!=64 || compile.states!=64 ||
        program.start()!=start || program.size()!=states) return false;
    for (int i=0;i<states;++i) {
        cx::RegexInstruction now{};
        if (!program.try_state(i,now) || now.op!=saved[i].op || now.byte!=saved[i].byte ||
            now.first!=saved[i].first || now.second!=saved[i].second) return false;
    }
    cx::RegexMatchResult recovered{};
    return cx::match_regex(program,input,cx::RegexMatchMode::full,recovered)==cx::RegexMatchStatus::matched &&
        recovered.begin==0 && recovered.end==64 && match_counts(recovered,states,64);
}

static bool modes() {
    cx::ByteBuffer pattern,input;
    cx::RegexProgram p;
    cx::RegexCompileResult report{};
    if (!load(pattern,"(a|ab)",6) || cx::compile_regex(pattern,p,report)!=cx::RegexCompileStatus::ok ||
        !load(input,"xxababc",7)) return false;
    cx::RegexMatchResult result{};
    if (cx::match_regex(p,input,cx::RegexMatchMode::search,result)!=cx::RegexMatchStatus::matched ||
        result.begin!=2 || result.end!=4 || !match_counts(result,p.size(),7)) return false;
    if (cx::match_regex(p,input,cx::RegexMatchMode::prefix,result)!=cx::RegexMatchStatus::no_match ||
        result.begin!=-1 || result.end!=-1) return false;
    if (!load(input,"ababc",5) || cx::match_regex(p,input,cx::RegexMatchMode::prefix,result)!=cx::RegexMatchStatus::matched ||
        result.begin!=0 || result.end!=2 || !match_counts(result,p.size(),5)) return false;
    if (cx::match_regex(p,input,cx::RegexMatchMode::full,result)!=cx::RegexMatchStatus::no_match) return false;
    if (!load(pattern,"^a+b?$",6) || cx::compile_regex(pattern,p,report)!=cx::RegexCompileStatus::ok ||
        !load(input,"aaab",4) || cx::match_regex(p,input,cx::RegexMatchMode::full,result)!=cx::RegexMatchStatus::matched ||
        result.begin!=0 || result.end!=4) return false;
    if (!load(input,"xaaa",4) || cx::match_regex(p,input,cx::RegexMatchMode::search,result)!=cx::RegexMatchStatus::no_match) return false;
    if (!load(pattern,"a.b",3) || cx::compile_regex(pattern,p,report)!=cx::RegexCompileStatus::ok ||
        !load(input,"a\nb",3) || cx::match_regex(p,input,cx::RegexMatchMode::full,result)!=cx::RegexMatchStatus::no_match ||
        !load(input,"a\0b",3) || cx::match_regex(p,input,cx::RegexMatchMode::full,result)!=cx::RegexMatchStatus::matched) return false;
    if (result.begin!=0 || result.end!=3) return false;
    cx::ScalarRegex facade;
    cx::RegexCompileResult compiled{};
    if (facade.ready() || facade.full_match(input,result)!=cx::RegexMatchStatus::invalid_program ||
        result.begin!=-1 || result.end!=-1 || !load(pattern,"a.b",3) ||
        facade.compile(pattern,compiled)!=cx::RegexCompileStatus::ok || !facade.ready() ||
        facade.state_count()!=compiled.states ||
        facade.full_match(input,result)!=cx::RegexMatchStatus::matched || result.begin!=0 || result.end!=3) return false;
    if (!load(pattern,"[a]",3) || facade.compile(pattern,compiled)!=cx::RegexCompileStatus::unsupported ||
        !facade.ready()) return false;
    return facade.full_match(input,result)==cx::RegexMatchStatus::matched && result.end==3;
}

int main() {
    if (!ambiguous()) return 1;
    if (!modes()) return 2;
    return 42;
}

