#include <cx/app/arguments.hpp>

#include <array>
#include <cassert>
#include <string>
#include <string_view>
#include <vector>

namespace {
using cx::Text;
using namespace cx::app;

void test_parse_values_and_ownership() {
    const std::array spec{
        ArgumentOption{"output", 'o', ArgumentMode::value, Repetition::reject},
        ArgumentOption{"verbose", 'v', ArgumentMode::flag, Repetition::last},
        ArgumentOption{"tag", {}, ArgumentMode::value, Repetition::append},
        ArgumentOption{"mode", {}, ArgumentMode::value, Repetition::last},
    };

    std::vector<Text> positionals;
    std::vector<Text> output_values;
    std::vector<Text> tag_values;
    std::vector<Text> mode_values;
    {
        std::string output = "path with spaces/\xE2\x98\x83";
        std::string tag = "first";
        std::string final_mode = "final";
        const std::array<std::string_view, 9> args{
            "", "--output", output, "-v", "--tag", tag, "--tag=second", "--mode=old", "--mode"};
        const std::array<std::string_view, 1> tail{"\xF0\x9F\x8C\x8D"};
        std::vector<std::string_view> all(args.begin(), args.end());
        all.push_back(final_mode);
        all.insert(all.end(), tail.begin(), tail.end());

        auto parsed = parse_arguments(spec, all);
        assert(parsed.has_value());
        positionals = parsed->positionals();
        assert(positionals.size() == 2);
        assert(positionals[0].utf8().empty());
        assert(positionals[1].utf8() == "\xF0\x9F\x8C\x8D");
        assert(parsed->find("output") != nullptr);
        output_values = *parsed->find("output");
        tag_values = *parsed->find("tag");
        mode_values = *parsed->find("mode");
        assert(parsed->find("verbose") != nullptr);
        assert(parsed->find("verbose")->size() == 1);
    }
    assert(output_values.size() == 1);
    assert(output_values[0].utf8() == "path with spaces/\xE2\x98\x83");
    assert(tag_values.size() == 2);
    assert(tag_values[0].utf8() == "first");
    assert(tag_values[1].utf8() == "second");
    assert(mode_values.size() == 1);
    assert(mode_values[0].utf8() == "final");
}

void test_option_terminator_and_errors() {
    const std::array spec{
        ArgumentOption{"name", 'n', ArgumentMode::value, Repetition::reject},
        ArgumentOption{"flag", 'f', ArgumentMode::flag, Repetition::reject},
    };
    {
        const std::array<std::string_view, 4> args{"--", "--flag", "-n", "value"};
        auto parsed = parse_arguments(spec, args);
        assert(parsed.has_value());
        assert(parsed->positionals().size() == 3);
        assert(parsed->positionals()[0].utf8() == "--flag");
        assert(parsed->positionals()[1].utf8() == "-n");
        assert(parsed->positionals()[2].utf8() == "value");
        assert(parsed->find("flag") == nullptr);
    }
    {
        const std::array<std::string_view, 1> args{"--name"};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed);
        assert(parsed.error().reason() == ArgumentErrorReason::missing_value);
        assert(parsed.error().argument_index() == 0);
    }
    {
        const std::array<std::string_view, 1> args{"--flag=yes"};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed);
        assert(parsed.error().reason() == ArgumentErrorReason::unexpected_value);
        assert(parsed.error().argument_index() == 0);
    }
    {
        const std::array<std::string_view, 2> args{"--name=one", "--name=two"};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed);
        assert(parsed.error().reason() == ArgumentErrorReason::repeated_option);
        assert(parsed.error().argument_index() == 1);
    }
}

void test_separate_value_error_indices() {
    const std::array spec{
        ArgumentOption{"name", 'n', ArgumentMode::value, Repetition::reject},
        ArgumentOption{"flag", 'f', ArgumentMode::flag, Repetition::reject},
    };
    {
        std::string literal = "--flag";
        const std::array<std::string_view, 2> args{"-n", literal};
        auto parsed = parse_arguments(spec, args);
        assert(parsed);
        literal.assign("changed");
        assert(parsed->find("name")->front().utf8() == "--flag");
        assert(parsed->find("flag") == nullptr);
    }
    {
        const std::array<std::string_view, 4> args{"--name", "first", "-n", "second"};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed && parsed.error().reason() == ArgumentErrorReason::repeated_option);
        assert(parsed.error().argument_index() == 2);
    }
    {
        const std::array<std::string_view, 3> args{"--name=first", "--name", "--"};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed && parsed.error().reason() == ArgumentErrorReason::missing_value);
        assert(parsed.error().argument_index() == 1);
    }
    {
        const std::string invalid{"x\0y", 3};
        const std::array<std::string_view, 2> args{"--name", invalid};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed && parsed.error().reason() == ArgumentErrorReason::embedded_nul);
        assert(parsed.error().argument_index() == 1 && parsed.error().byte_offset() == 1);
    }
}
void test_input_boundaries_and_bounded_counts() {
    const std::array spec{
        ArgumentOption{"item", {}, ArgumentMode::value, Repetition::append},
    };
    {
        const std::string embedded{"ok\0bad", 6};
        const std::array<std::string_view, 1> args{embedded};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed);
        assert(parsed.error().reason() == ArgumentErrorReason::embedded_nul);
        assert(parsed.error().argument_index() == 0);
        assert(parsed.error().byte_offset() == 2);
    }
    {
        const std::string invalid{"x\xC3", 2};
        const std::array<std::string_view, 1> args{invalid};
        auto parsed = parse_arguments(spec, args);
        assert(!parsed);
        assert(parsed.error().reason() == ArgumentErrorReason::invalid_utf8);
        assert(parsed.error().argument_index() == 0);
        assert(parsed.error().byte_offset() == 1);
    }
    {
        const std::array<std::string_view, 3> args{"--item=a", "--item=", "--item=c"};
        auto parsed = parse_arguments(spec, args);
        assert(parsed.has_value());
        const auto *values = parsed->find("item");
        assert(values != nullptr && values->size() == 3);
        assert((*values)[0].utf8() == "a");
        assert((*values)[1].utf8().empty());
        assert((*values)[2].utf8() == "c");
    }
    {
        const std::array invalid_spec{
            ArgumentOption{"bad_name", {}, ArgumentMode::flag, Repetition::reject},
        };
        const std::array<std::string_view, 0> args{};
        auto parsed = parse_arguments(invalid_spec, args);
        assert(!parsed);
        assert(parsed.error().reason() == ArgumentErrorReason::invalid_specification);
        assert(parsed.error().argument_index() == 0);
    }
}
} // namespace

int main() {
    test_parse_values_and_ownership();
    test_option_terminator_and_errors();
    test_input_boundaries_and_bounded_counts();
    test_separate_value_error_indices();
}
