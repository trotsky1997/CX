// SPDX-License-Identifier: Apache-2.0
#include <cx/core/model.hpp>
#include <cassert>

namespace c = cx::core;
using Score = cx::Bounded<int,0,99>;
struct Student {
    Score score = *Score::make(0);
    std::optional<std::string> nickname;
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

int main() {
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
    assert(!c::json::parse<Class>(good,{.limits={.depth=2}}));
    assert(!c::json::parse<Student>(R"({"score":18446744073709551615})"));
    assert(!c::json::parse<Student>(R"({"score":1,"score":2})"));
    assert(!c::json::parse<Student>(R"({"score":"12"})"));
    assert(c::json::parse<Student>(R"({"score":"12"})",{.conversion=c::Conversion::integer_strings}));
    assert(!c::json::parse<Class>(R"({"members":[],"open":true})"));
    assert(!c::json::parse<Conflict>(R"({"id":1})") && !c::json::schema<Conflict>());
    x->students.clear();
    assert(!c::json::encode(*x));
}
