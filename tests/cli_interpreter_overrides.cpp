// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include "cli_argument_lists.hpp"

int main() {
    using namespace cx;
    using namespace cx::cli;

    Command run("run", "Run");
    int steps = 100;
    string argv0 = "default";
    bool argv = false;
    bool json = false;
    auto *max_steps = run.option("--max-steps", steps);
    auto *arg_zero = run.option("--argv0", argv0);
    auto *arguments = run.flag("--argv", argv);
    run.flag("--json", json);
    string mode;
    run.option("--mode", mode);
    run.option("--entry", argv0);
    run.option("--cwd", argv0);
    run.option("--max-depth", steps);
    run.option("--max-memory", steps);
    run.option("--max-objects", steps);
    run.option("--max-output", steps);

    if (interpreter_override_key("--max-steps") == nullptr) return 1;
    if (max_steps->given()) return 2;
    if (arg_zero->given() || arguments->given()) return 3;

    if (!run.parse({"cx", "run", "--json", "--max-steps", "0",
                    "--argv0", "", "--argv", "--mode=compile"})) return 4;
    if (!max_steps->given() || steps != 0) return 5;
    if (!arg_zero->given() || !argv0.empty()) return 6;
    if (!arguments->given() || !argv) return 7;
    if (!json) return 8;

    std::set<string> given;
    collect_interpreter_overrides(run, given);
    if (given.size() != 3 || !given.contains("argv") || !given.contains("argv0") ||
        !given.contains("steps")) return 9;
    if (mode != "compile") return 10;

    Command absent("run", "Run");
    int absent_steps = 9;
    auto *absent_field = absent.option("--max-steps", absent_steps);
    if (!absent.parse({"cx", "run"})) return 11;
    if (absent_field->given() || absent_steps != 9) return 12;
    given.clear();
    collect_interpreter_overrides(absent, given);
    if (!given.empty()) return 13;
    Command same("run", "Run");
    same.option("--max-steps", absent_steps);
    if (!same.parse({"cx", "run", "--max-steps=9"})) return 14;
    collect_interpreter_overrides(same, given);
    if (given.size() != 1 || !given.contains("steps") || absent_steps != 9) return 15;
    return 0;
}
