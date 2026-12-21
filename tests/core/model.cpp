// SPDX-License-Identifier: Apache-2.0
#include <cx/core/model.hpp>
#include <cassert>

namespace c = cx::core;
using Score = cx::Bounded<int,0,99>;
struct Student {
    Score score = *Score::make(0);
    std::optional<std::string> nickname;
};
struct DescribedStudent {
    Score number = *Score::make(0);
    std::optional<std::string> label;
};
template<> struct c::Model<DescribedStudent> {
    static constexpr auto fields = std::tuple{c::field("score",&DescribedStudent::number),
                                              c::field("nickname",&DescribedStudent::label)};
};
struct Class { std::vector<Student> students; bool open{}; };
struct Conflict { int x{}, y{}; };
#ifndef CX_CORE_REFLECTION
template<> struct c::Model<Student> {
    static constexpr auto fields = std::tuple{c::field("score",&Student::score),
                                              c::field("nickname",&Student::nickname)};
};
#endif
template<> struct c::Model<Class> {
    static constexpr auto fields = std::tuple{c::field("members",&Class::students),
                                              c::field("open",&Class::open)};
    static bool valid(const Class& group) { return !group.open || !group.students.empty(); }
};
template<> struct c::Model<Conflict> {
    static constexpr auto fields = std::tuple{c::field("id",&Conflict::x), c::field("id",&Conflict::y)};
};

// In the C++26 run Student is reflected. DescribedStudent always uses aliases.
// Compare both in the same executable, including diagnostics and Schema.
void model_parity() {
    using Explicit = std::vector<DescribedStudent>;
    using Automatic = std::vector<Student>;
    auto explicit_schema = c::json::schema<Explicit>();
    auto automatic_schema = c::json::schema<Automatic>();
    assert(explicit_schema && automatic_schema && *explicit_schema == *automatic_schema);
    for (auto text : {R"([{"score":0},{"score":99,"nickname":"A"}])",
                      R"([{"score":1,"nickname":null}])"}) {
        auto a = c::json::parse<Explicit>(text);
        auto b = c::json::parse<Automatic>(text);
        assert(a && b);
        auto first = c::json::encode(*a);
        auto second = c::json::encode(*b);
        assert(first && second && *first == *second);
    }
    for (auto text : {R"([{"score":-1},{"score":100,"nickname":true}])",
                      R"([{"extra":1}])", R"([{"score":"4"}])"}) {
        auto a = c::json::parse<Explicit>(text);
        auto b = c::json::parse<Automatic>(text);
        assert(!a && !b && a.error().issues == b.error().issues);
    }
}

int main() {
    model_parity();
    const auto good = R"({"members":[{"score":99}],"open":true})";
    assert(c::json::parse<Score>("99") && !c::json::parse<Score>("100"));
    assert(c::json::parse<std::vector<Score>>("[0,99]"));
    assert(c::json::parse<std::optional<Score>>("null"));
    assert(!c::json::parse<std::optional<Score>>("100"));
    auto x = c::json::parse<Class>(good);
    assert(x && x->students[0].score.value() == 99);
    auto text = c::json::encode(*x);
    assert(text && c::json::parse<Class>(*text));
    auto schema = c::json::schema<Class>();
    assert(schema);
    auto doc = c::json::Value::parse(*schema);
    assert(doc["properties"]["members"]["items"]["properties"]["score"]["maximum"] == 99);
    assert(doc.at("x-cx-runtime-rule") == true);
    assert(cx::write("config.json",good));
    assert(cx::file("config.json").json<Class>());
    auto errors = c::json::parse<Class>(R"({"members":[{"score":100},{"score":-1}],"x/y~":"secret"})");
    assert(!errors && errors.error().issues.size() == 4);
    assert(errors.error().issues[0].pointer == "/members/0/score");
    assert(errors.error().issues[0].code == "cx.core.out_of_range");
    assert(errors.error().issues[3].pointer == "/x~1y~0");
    auto limited = c::json::parse<Class>(R"({"x":0})",{.limits={.errors=1}});
    assert(!limited && limited.error().truncated && limited.error().issues.size() == 1);
    assert(!c::json::parse<Class>(good,{.limits={.bytes=1}}));
    auto deep = c::json::parse<Class>(good,{.limits={.depth=2}});
    assert(!deep && deep.error().issues.at(0).pointer == "/members/0");
    assert(c::json::parse<Class>(good,{.limits={.depth=3}}));
    assert(!c::json::parse<Student>(R"({"score":18446744073709551615})"));
    assert(!c::json::parse<Student>(R"({"score":1,"score":2})"));
    auto nested = c::json::parse<Class>(R"({"members":[{},{"a/b~":1,"a/b~":2}]})");
    assert(!nested && nested.error().issues.at(0).code == "cx.model.duplicate");
    assert(nested.error().issues.at(0).pointer == "/members/1/a~1b~0");
    auto duplicate = c::json::parse<Class>(R"({"members":[0,0,{"":1,"":2}]})");
    assert(!duplicate && duplicate.error().issues.at(0).pointer == "/members/2/");
    auto capped = cx::file("config.json").json<Class>({.bytes=1,.errors=0});
    assert(!capped && capped.error().issues.empty() && capped.error().truncated);
    assert(!c::json::parse<Student>(R"({"score":"12"})"));
    assert(c::json::parse<Student>(R"({"score":"12"})",{.conversion=c::Conversion::integer_strings}));
    auto wide = c::json::parse<Score>(R"("18446744073709551616")",
                                    {.conversion=c::Conversion::integer_strings});
    assert(!wide && wide.error().issues.at(0).code == "cx.core.out_of_range");
    assert(!c::json::parse<Class>(R"({"members":[],"open":true})"));
    assert(!c::json::parse<Conflict>(R"({"id":1})") && !c::json::schema<Conflict>());
    x->students.clear();
    assert(!c::json::encode(*x));
}
