// SPDX-License-Identifier: Apache-2.0
#include <cx/config.hpp>

#include <iostream>
#include <optional>
#include <string_view>

struct AppConfig {
    cx::Text service_name;
    cx::Path workspace_dir;
    std::optional<cx::Path> cache_dir;

    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&AppConfig::service_name>("service_name").length(1, 64),
            cx::model::field<&AppConfig::workspace_dir>("workspace_dir")
                .describe("Primary workspace directory"),
            cx::model::field<&AppConfig::cache_dir>("cache_dir").defaulted());
    }
};

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "Usage: core-config <target-config-path>\n";
        return 2;
    }

    auto target = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!target) {
        std::cerr << "Invalid target path: " << target.error().code() << '\n';
        return 2;
    }

    auto service_name = cx::Text::from_utf8("cx-worker");
    auto workspace_dir = cx::Path::from_utf8("workspace/data");
    if (!service_name || !workspace_dir)
        return 2;

    AppConfig initial{
        std::move(*service_name),
        std::move(*workspace_dir),
        std::nullopt,
    };

    auto saved = cx::save_config_atomic(*target, initial);
    if (!saved) {
        const auto &err = saved.error();
        std::cerr << "Save failed: " << err.code() << " (" << err.operation() << ")\n";
        if (const auto *write_err = err.write_error())
            std::cerr << "Atomic write error: " << write_err->message() << '\n';
        else if (const auto *model_err = err.validation_error())
            std::cerr << "Model error count: " << model_err->errors.size() << '\n';
        return 1;
    }

    std::cout << "Saved " << saved->accepted_bytes() << " bytes atomically.\n";

    auto loaded = cx::load_config<AppConfig>(
        cx::fs::file(*target),
        cx::io::ReadOptions{.max_bytes = 64u * 1024u});
    if (!loaded) {
        const auto &err = loaded.error();
        std::cerr << "Load failed: " << err.code() << " (" << err.operation() << ")\n";
        if (const auto *content_err = err.content_error())
            std::cerr << "Content error: " << content_err->code() << '\n';
        else if (const auto *model_err = err.validation_error())
            std::cerr << "Validation issue count: " << model_err->errors.size() << '\n';
        return 1;
    }

    auto loaded_workspace = loaded->workspace_dir.to_text();
    if (!loaded_workspace)
        return 1;

    std::cout << "Loaded service_name=" << loaded->service_name.utf8()
              << " workspace_dir=" << loaded_workspace->utf8() << '\n';
    return 0;
}
