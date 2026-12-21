// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>

namespace m = cx::model;

// Exercise the same constraints and wire format with either language profile.
struct User {
#ifdef TEST_REFLECTION
    [[=m::alias("displayName")]] [[=m::length{2, 12}]] std::string name;
    [[=m::bounds{1, 150}]] int age;
    [[=m::defaulted]] std::optional<std::string> comment;
    [[=m::strict]] [[=m::defaulted]] int groups = 1;
#else
    std::string name;
    int age;
    std::optional<std::string> comment;
    int groups = 1;
    static constexpr auto cx_fields() {
        return m::fields(m::field<&User::name>("name").alias("displayName").length(2, 12),
                         m::field<&User::age>("age").range(1, 150),
                         m::field<&User::comment>("comment").defaulted(),
                         m::field<&User::groups>("groups").defaulted().strict());
    }
#endif
    bool operator==(const User&) const = default;
};
struct Team {
    int seats;
    std::vector<User> members;
    std::vector<bool> flags;
    std::array<int, 2> window{};
    std::map<std::string, double> scores;
    std::optional<User> backup;
    static constexpr auto cx_fields() {
        return m::fields(m::field<&Team::seats>("seats").range(1, 10).describe("Total seats"),
                         m::field<&Team::members>("members").length(1, 3),
                         m::field<&Team::flags>("flags").defaulted(),
                         m::field<&Team::window>("window").defaulted(),
                         m::field<&Team::scores>("scores").defaulted(),
                         m::field<&Team::backup>("backup").defaulted());
    }
    static void cx_validate(const Team& t, m::issues& errors) {
        if (t.members.size() > static_cast<std::size_t>(t.seats))
            errors.add("seats", "capacity", "Not enough seats");
        if (t.window.at(0) > t.window.at(1))
            errors.add("window", "order", "End precedes start");
    }
    bool operator==(const Team&) const = default;
};

struct Node {
    int id{};
    std::vector<Node> children;
};
constexpr auto cx_fields(std::type_identity<Node>) {
    return m::fields(m::field<&Node::id>("id"), m::field<&Node::children>("children").defaulted());
}

struct Escaped { User first; User second; };
constexpr auto cx_fields(std::type_identity<Escaped>) {
    return m::fields(m::field<&Escaped::first>("a/~ b"), m::field<&Escaped::second>("second"));
}

struct InvalidDefault {
    int count = -1;
    static constexpr auto cx_fields() {
        return m::fields(m::field<&InvalidDefault::count>("count").ge(0).defaulted());
    }
};

struct Required { std::optional<int> value; };
constexpr auto cx_fields(std::type_identity<Required>) {
    return m::fields(m::field<&Required::value>("value"));
}

template<class T>
bool fails(std::string_view s, std::string_view reason, m::options options = {}) {
    auto result = m::validate_json<T>(s, options);
    if (result || result.error().errors.empty()) return false;
    return result.error().errors.front().type == reason;
}

int main() {
    const std::string_view raw = R"({"seats":2,"members":[{"displayName":"小满","age":29}],"window":[2,5],"flags":[true,false],"scores":{"user":4.5}})";
    auto team = m::validate_json<Team>(raw);
    assert(team && team->members.size() == 1);
    assert(team->members.front().name == "小满" && team->members.front().groups == 1);
    assert(!team->members.front().comment && !team->backup);
    assert(team->scores.at("user") == 4.5 && !team->flags[1]);
    auto wire = m::dump_json(*team);
    assert(wire && m::validate_json<Team>(*wire).value() == *team);
    auto data = m::dump(*team);
    assert(data && m::validate<Team>(data.value()).value() == *team);

    auto invalid = m::validate_json<Team>(
        R"({"seats":0,"members":[{"displayName":"小","age":true},{"age":151}],"window":[1],"extra":"DO_NOT_DISCLOSE"})");
    assert(!invalid && invalid.error().errors.size() == 7);
    const auto& e = invalid.error().errors;
    assert(e[0].type == "greater_than_equal");
    assert(e[1].type == "string_too_short");
    assert(e[2].type == "int_type");
    assert(e[3].type == "missing");
    assert(e[4].type == "less_than_equal");
    assert(e[5].type == "array_size" && e[6].type == "extra_forbidden");
    assert(e[2].loc == m::location({"members",std::size_t(0),"age"}));
    assert(e[3].loc == m::location({"members",std::size_t(1),"displayName"}));
    assert(invalid.error().json().find("DO_NOT_DISCLOSE") == std::string::npos);

    auto cross = m::validate_json<Team>(
        R"({"seats":1,"members":[{"displayName":"Li","age":2},{"displayName":"Su","age":2}],"window":[3,1]})");
    assert(!cross && cross.error().errors.size() == 2);
    assert(cross.error().errors.front().type == "capacity" && cross.error().errors.back().type == "order");
    assert(fails<User>(R"({"displayName":"Li","age":"3"})", "int_type"));
    m::options relaxed{.types=m::typing::coerce,.extra_fields=m::extra::ignore};
    auto parsed = m::validate_json<User>(R"({"displayName":"Li","age":"3","ignored":45})",relaxed);
    assert(parsed && parsed->age == 3);
    assert(fails<User>(R"({"displayName":"Li","age":3,"groups":"2"})","int_type",relaxed));
    assert(fails<User>(R"({"displayName":"Li","age":3,"extra":1})","extra_forbidden"));
    assert(fails<User>(R"({"displayName":"Li","age":3,"age":4})","json_invalid"));
    assert(fails<Required>("{}","missing"));
    assert(!m::validate_json<Required>(R"({"value":null})")->value);
    assert(fails<InvalidDefault>("{}","greater_than_equal"));
    assert(fails<std::vector<User>>("[] {}","json_invalid"));
    assert(fails<int>("true","int_type",relaxed) && fails<int>("1.0","int_type",relaxed));
    for (auto text : {R"("1 ")", R"("1x")", R"("+1")", R"("01")", R"("NaN")"})
        assert(!m::validate_json<int>(text,relaxed));
    assert(m::validate_json<bool>(R"("false")",relaxed).value() == false);
    assert(fails<bool>("1","bool_type",relaxed) && fails<int>("null","int_type"));
    assert(fails<unsigned>("-1","int_range"));
    assert(fails<std::int8_t>("128","int_range"));
    assert(fails<std::uint8_t>("256","int_range"));
    assert(m::validate_json<std::int64_t>("-9223372036854775808").value() == std::numeric_limits<std::int64_t>::min());
    assert(m::dump_json(m::validate_json<std::uint64_t>("18446744073709551615").value()) == "18446744073709551615");
    assert(fails<std::uint64_t>("18446744073709551616","json_invalid"));
    assert(fails<float>("1.0e100","float_range"));
    assert(fails<float>("1.0e-120","float_range"));
    assert(!m::dump_json(std::numeric_limits<double>::quiet_NaN()));
    assert(!m::dump_json(std::numeric_limits<double>::infinity()));
    assert(!m::dump_json(std::string("\xff")));
    assert(fails<std::string>("\"\xed\xa0\x80\"","json_invalid"));
    assert(fails<std::string>(R"("\uD800")","json_invalid"));
    assert(m::validate_json<User>(R"({"displayName":"\ud83d\ude03a","age":8})"));
    assert(fails<User>(R"({"displayName":"\ud83d\ude03","age":8})","string_too_short"));
    assert(fails<Team>(raw,"input_too_large",{.max_bytes=3}));
    assert(!m::dump_json(*team,{.max_bytes=3}));
    assert(fails<std::vector<int>>("[1,2]","collection_limit",{.max_items=1}));
    assert(fails<std::vector<std::vector<int>>>("[[1]]","recursion_limit",{.max_depth=1}));
    auto limited=m::validate_json<Team>(R"({"unknown":3})",{.max_errors=1});
    assert(!limited && limited.error().truncated && limited.error().errors.size()==1);
    auto tree=m::validate_json<Node>(R"({"id":0,"children":[{"id":3}]})");
    assert(tree && tree->children.front().id==3);
    auto malformed=m::validate_json<Node>("{");
    assert(!malformed && malformed.error().errors.front().offset.has_value());
    team->members.front().age = -1;
    assert(!m::dump_json(*team));
    bool invalid_default=false;
    try { (void)m::schema_json<InvalidDefault>(); }
    catch (const std::domain_error&) { invalid_default=true; }
    assert(invalid_default);

    std::cout << wire.value() << '\n' << invalid.error().json() << '\n'
              << m::schema_json<Team>() << '\n' << m::schema_json<Node>() << '\n'
              << m::schema_json<Escaped>() << '\n';
}
