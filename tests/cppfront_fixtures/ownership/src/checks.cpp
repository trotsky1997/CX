#include "owner.hpp"

const Text& cpp_ref(const Text& s) { return s; }
View cpp_view(const Text& s) { return s; }
Span cpp_span(const Values& v) { return v; }
int cpp_use(const View& word) { return word == "live" ? 19 : -1; }
int cpp_range(const Span& a) { return a.size() == 2 && a.back() == 23 ? 23 : -1; }
Token cpp_make() { return std::make_unique<int>(42); }
int cpp_peek(const Token& p) { return p ? *p : -1; }
int cpp_take(Token p) { return cpp_peek(p); }

Text cpp_initial(bool fail) { return fail ? "alarm" : "live"; }
void cpp_handoff(const Text& s) { if (s == "alarm") throw 77; }
int cpp_observe(const Text& s) {
    if (s == "alarm") return 17;
    if (s == "ready") return 91;
    return s == "live" ? 19 : -1;
}

int check_owners() {
    Text text = "live";
    Values values{19, 23};
    if (cpp_use(relay_text(text)) + cpp_range(relay_span(values)) != 42) return 1;
    if (last_uses() != 42) return 2;
    if (relay_token(cpp_make()) != 42) return 3;
    if (renew_token() != 42 || throw_token(false) != 42) return 4;
    try {
        (void)throw_token(true);
        return 5;
    } catch (int code) {
        if (code != 42) return 6;
    }
    return 0;
}
