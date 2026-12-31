// SPDX-License-Identifier: Apache-2.0
#include "scenario_observation.hpp"

// Pass a fresh path. A directory in place of the target forces a failing
// rename even when the test runs as root. Retain the tree for inspection.
int main(int argc, char **argv) {
    using namespace cx;
    if (argc != 2)
        return 1;
    const Path root = path(argv[1]);
    if (!fs::create_directory(root))
        return 2;
    services::SystemClock clock;
    scenario_observation::Disk files;
    scenario_observation::Recorder<services::SystemClock, scenario_observation::Disk> recorder(
        &clock, &files);
    Json evidence = Json::object();
    auto result = recorder.measure(evidence, [] { return internal::ProcessResult{0, "42", ""}; });
    if (result.out != "42" || evidence.at("unixMs") <= 0 || evidence.at("elapsedMs") < 0)
        return 3;
    auto saved = root / "history/observation.json";
    recorder.publish(saved, evidence);
    if (scenario_observation::load(&files, saved) != evidence)
        return 4;
    auto blocked = root / "history/blocked.json";
    if (!fs::create_directory(blocked))
        return 5;
    try {
        recorder.publish(blocked, evidence);
        return 6;
    } catch (const internal::Failure &error) {
        if (error.code != "write")
            return 7;
    }
    for (auto &entry : fs::directory_iterator(root / "history"))
        if (entry.path() != saved && entry.path() != blocked)
            return 8;
    if (!fs::is_directory(blocked) || scenario_observation::load(&files, saved) != evidence)
        return 9;
    return 0;
}
