// SPDX-License-Identifier: Apache-2.0
#include "cli_manifest.hpp"

int main() {
    using namespace cx;
    using namespace cx::cli;

    int value = 0;
    Field any("-a,--alpha", CliDestination(value), "alpha");
    any.split(',');
    auto any_json = field_manifest(any);

    Strings choices{"red", "blue"};
    Field choice("--color", CliDestination(value), "color");
    choice.choices(choices);
    auto choice_json = field_manifest(choice);

    Field range("--range", CliDestination(value), "range");
    range.between(2, 9);
    auto range_json = field_manifest(range);

    Field positive("--positive", CliDestination(value), "positive");
    positive.positive();
    auto positive_json = field_manifest(positive);

    Field nonnegative("--nonnegative", CliDestination(value), "nonnegative");
    nonnegative.nonnegative();
    auto nonnegative_json = field_manifest(nonnegative);

    Field empty("--empty", CliDestination(value), "empty");
    auto empty_json = field_manifest(empty);

    Field prerequisite("--prerequisite", CliDestination(value), "prerequisite");
    Field conflict("--conflict", CliDestination(value), "conflict");
    Field constrained("--constrained", CliDestination(value), "constrained");
    constrained.needs(&prerequisite)->excludes(&conflict);
    auto constrained_json = field_manifest(constrained);

    if (any_json.at("name") != "--alpha") return 1;
    if (any_json.at("names").at(0) != "-a") return 2;
    if (any_json.at("names").at(1) != "--alpha") return 3;
    if (any_json.at("separator") != ",") return 4;
    if (any_json.at("validation").at("kind") != "any") return 5;
    if (choice_json.at("validation").at("kind") != "choices") return 6;
    if (choice_json.at("validation").at("choices").at(0) != "red") return 7;
    if (choice_json.at("validation").at("choices").at(1) != "blue") return 8;
    if (range_json.at("validation").at("kind") != "range") return 9;
    if (range_json.at("validation").at("min") != 2) return 10;
    if (range_json.at("validation").at("max") != 9) return 11;
    if (positive_json.at("validation").at("kind") != "positive") return 12;
    if (nonnegative_json.at("validation").at("kind") != "nonnegative") return 13;
    if (empty_json.at("conflicts").size() != 0) return 14;
    if (empty_json.at("requires").size() != 0) return 15;
    if (constrained_json.at("conflicts").at(0) != "--conflict") return 16;
    if (constrained_json.at("requires").at(0) != "--prerequisite") return 17;

    choice.allowed[0] = "green";
    any.name = "--changed";
    any.description = "changed";
    prerequisite.name = "--changed-prerequisite";
    conflict.name = "--changed-conflict";
    if (choice_json.at("validation").at("choices").at(0) != "red") return 18;
    if (any_json.at("name") != "--alpha") return 19;
    if (any_json.at("description") != "alpha") return 20;
    if (constrained_json.at("conflicts").at(0) != "--conflict") return 21;
    if (constrained_json.at("requires").at(0) != "--prerequisite") return 22;

    return 42;
}
