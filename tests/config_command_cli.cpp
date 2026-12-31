// SPDX-License-Identifier: Apache-2.0
// Provide a directory argument to the production project config handler.
#include "config_options.hpp"
#include "project_selection.hpp"
#include "console_bytes.hpp"

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    try {
        cx::Options options;
        options.command = "config";
        cx::cli::Command config("config", "Show resolved settings, validate TOML or explain a field");
        cx::cli::bind_project_options(&config, options);
        cx::cli::bind_config_options(&config, options);
        cx::Strings args = {"cx", "config"};
        for (int i = 2; i < argc; ++i)
            args.emplace_back(argv[i]);
        if (!config.parse(args))
            return cx::console::out(config.usage()) ? 0 : 1;
        return cx::config_command(options, cx::path(argv[1]));
    } catch (const cx::cli::Invalid &error) {
        cx::console::err(error.message, '\n');
        return error.status;
    } catch (const cx::internal::Failure &error) {
        cx::console::err(error.code, ": ", error.what(), '\n');
        return 1;
    }
}
