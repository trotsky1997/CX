import std;
import cx.model;

struct Member {
    [[=cx::model::alias("displayName")]] [[=cx::model::length{2, 40}]]
    std::string name;
    [[=cx::model::bounds{1, 150}]] int age;
    [[=cx::model::defaulted]] std::optional<std::string> city;
};

struct Team {
    [[=cx::model::length{1, 8}]] std::vector<Member> members;
    [[=cx::model::bounds{1, 8}]] int seats;
    [[=cx::model::defaulted]] bool active = true;

    static void cx_validate(const Team& team, cx::model::issues& errors) {
        if (team.members.size() > static_cast<std::size_t>(team.seats))
            errors.add("seats", "capacity", "Not enough seats for the listed members");
    }
};

int main() {
    auto result = cx::model::validate_json<Team>(
        R"({"members":[{"displayName":"小满","age":23}],"seats":2})");
    if (!result) {
        std::cerr << result.error().json() << '\n';
        return 1;
    }
    auto text = cx::model::dump_json(result.value());
    if (!text) return 2;
    std::cout << text.value() << '\n';

    auto invalid = cx::model::validate_json<Team>(
        R"({"members":[{"displayName":"A","age":-1},{"age":"29"}],"seats":2})");
    if (invalid) return 3;
    std::cout << invalid.error().json() << '\n';
    std::cout << cx::model::schema_json<Team>() << '\n';
}
